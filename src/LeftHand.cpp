#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/LeftHand.h"
#include "fusionframework/LeftHandRules.h"

#include "GameIDs.h"
#include "Ordered.h"
#include "fusionframework/InputHandlers.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Moved from Northern Fables' DualWield.cpp (in game there since 2026-11) and B21_DualWield's LeftHand.cpp.
namespace fusionframework::lefthand {
// tes/OffhandHud.cpp: Fusion HUD's Pip-Boy hint and favorites action.
void RegisterOffhandHud();
void PressPipboyOffhand();
// The first left-hand key's name ("G").
std::string KeyCap();
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kShieldObject = 29;  // HumanRace DATA ShieldBipedObject: where a weapon at index 1 goes
constexpr auto kSettle = std::chrono::milliseconds(500);
constexpr std::uint32_t kAnyStack = 0xFFFFFFFF;  // the engine's "look the worn stack up"

RE::BGSEquipSlot* rightSlot{};
RE::BGSEquipSlot* leftSlot{};
thread_local bool ownUnequip{};  // Unequip runs the engine's unequip, which may come back through the unequip hooks
// Game thread only.
std::unordered_map<std::uint32_t, Clock::time_point> stale, lost;
std::unordered_set<std::uint32_t> reattached;
// Actors whose left weapon the engine took out itself and nothing has filled or emptied the hand since.
std::unordered_set<std::uint32_t> displaced;
std::unordered_map<std::uint32_t, const RE::TESForm*> lastLeft, lastRight;
// The hands Maintain last logged, per actor.
std::unordered_map<std::uint32_t, std::pair<const RE::TESForm*, const RE::TESForm*>> seenHands;
std::vector<Rule> rules;
std::vector<OffhandRule> offhandRules;
// Written on the game thread, read by Fusion HUD's UI thread.
std::atomic<const RE::TESForm*> offhand{};
thread_local std::uint32_t firingIndex{};
// Read by the input handler.
std::mutex keysLock;
std::vector<std::uint32_t> keys;

bool IsPlayer(const RE::Actor& actor)
{
    return &actor == RE::PlayerCharacter::GetSingleton();
}

bool Weapon(const RE::TESForm* form)
{
    return form && form->GetFormType() == RE::ENUM_FORM_ID::kWEAP;
}

bool HumanSlots(const RE::TESRace* race)
{
    return race && race->equipSlotArray.size() > kLeftIndex && race->equipSlotArray[kRightIndex].equipSlot == rightSlot &&
        race->equipSlotArray[kLeftIndex].equipSlot == leftSlot;
}

// The slot a default equip records for the weapon.
RE::BGSEquipSlot* OwnSlot(const RE::BGSObjectInstance& item)
{
    const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) return nullptr;
    const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(item.instanceData.get());
    return data ? data->equipSlot : weapon->weaponData.equipSlot;
}

// FO4 guns equip as BothHandsLeftOptional (04334D: RightHand + optional LeftHand), which conflicts with LeftHand
// (BGSEquipSlot::CheckForSlotConflict): a left equip takes the right gun out (in game 2026-11-11). While the left hand
// is in use the right weapon is recorded as RightHand; afterwards as its own slot again.
void RecordRightSlot(RE::Actor& actor, bool rightHandOnly)
{
    auto* data = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
    if (!data) return;
    RE::BSAutoLock guard(data->equippedItemsLock);
    for (auto& item : data->equippedItems) {
        if (item.equipIndex.index != kRightIndex || !Weapon(item.item.object)) continue;
        if (auto* slot = rightHandOnly ? rightSlot : OwnSlot(item.item)) item.equipSlot = slot;
    }
}

std::uint8_t CullCounter(const RE::Actor& actor)
{
    const auto* data = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
    return data ? static_cast<std::uint8_t>(data->weaponCullCounter) : 0;
}

void ClearStuckSwitchCull(RE::Actor& actor)
{
    if (!StuckSwitchCull(std::to_underlying(actor.weaponState), CullCounter(actor))) return;
    if (actor.currentProcess->SetWeaponBonesCulled(actor, false, RE::WEAPON_CULL_TYPE::kWeaponSwitch))
        spdlog::info("left hand: {:08X} weapons drawn but still weapon-switch culled (no weaponDraw); unculled", actor.GetFormID());
}

// AttachToParent culls the left weapon by the weapon state at attach time only. Afterwards the WeaponLeft bone
// follows the Weapon bone, which the native weapon culling drives.
void FollowRightCull(RE::Actor& actor)
{
    static const RE::BSFixedString weaponName("Weapon"), leftName("WeaponLeft");
    for (const bool firstPerson : { false, true }) {
        const auto& biped = actor.GetBiped(firstPerson);
        if (!biped) continue;
        auto* object = biped->GetBipObject(static_cast<RE::BIPED_OBJECT>(kShieldObject));
        if (!object || !object->partClone) continue;
        if (object->partClone->GetAppCulled()) object->partClone->SetAppCulled(false);
        auto* root = biped->GetRoot();
        auto* weapon = root ? RE::BSUtilities::GetObjectByName(root, weaponName, true, true) : nullptr;
        auto* left = root ? RE::BSUtilities::GetObjectByName(root, leftName, true, true) : nullptr;
        if (weapon && left && left->GetAppCulled() != weapon->GetAppCulled()) left->SetAppCulled(weapon->GetAppCulled());
    }
}

// Index of the form's first worn stack; kAnyStack when none is.
std::uint32_t EquippedStack(RE::Actor& actor, const RE::TESForm* object)
{
    auto* list = actor.inventoryList;
    if (!list) return kAnyStack;
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
    for (const auto& item : list->data) {
        if (item.object != object) continue;
        std::uint32_t stackID = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
            if (stack->IsEquipped()) return stackID;
    }
    return kAnyStack;
}

// Both hands with the slot each was recorded in, and every worn weapon stack: logged with each change.
std::string Hands(RE::Actor& actor)
{
    std::string out;
    if (auto* data = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr) {
        RE::BSAutoLock guard(data->equippedItemsLock);
        for (const auto& item : data->equippedItems)
            out += std::format("index{} {:08X} slot {:08X} | ", item.equipIndex.index, item.item.object ? item.item.object->GetFormID() : 0,
                item.equipSlot ? item.equipSlot->GetFormID() : 0);
    }
    if (auto* list = actor.inventoryList) {
        RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
        for (const auto& item : list->data) {
            if (!Weapon(item.object)) continue;
            std::uint32_t stackID = 0;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
                if (stack->IsEquipped())
                    out += std::format("[{:08X} stack {} count {} flags {:#x}] ", item.object->GetFormID(), stackID, stack->GetCount(),
                        stack->flags.underlying());
        }
    }
    return out;
}

struct ClearWorn final : RE::BGSInventoryItem::StackDataWriteFunctor {
    ClearWorn() { shouldSplitStacks = false; }
    void WriteDataImpl(RE::TESBoundObject&, RE::BGSInventoryItem::Stack& stack) override { stack.flags.reset(RE::BGSInventoryItem::Stack::Flag::kSlotMask); }
};

void ClearWornFlag(RE::Actor& actor, const RE::TESForm* object)
{
    RE::BGSInventoryItem::FindEquippedStackFunctor worn;
    ClearWorn clear;
    actor.FindAndWriteStackDataForInventoryItem(static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(object)), worn, clear);
}

// Empties the shield biped object of both bipeds.
void Remove3D(RE::Actor& actor, bool queue)
{
    static REL::Relocation<void (*)(RE::BipedAnim*, RE::BIPED_OBJECT, bool)> removeWeapon{ ids::LeftHand::RemoveBipedWeapon };
    for (const bool firstPerson : { false, true }) {
        const auto& biped = actor.GetBiped(firstPerson);
        if (biped && (!firstPerson || IsPlayer(actor))) removeWeapon(biped.get(), static_cast<RE::BIPED_OBJECT>(kShieldObject), queue);
    }
}

void EquipDefault(RE::Actor& actor, const RE::TESForm* form)
{
    auto* object = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(form));
    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, { object, nullptr }, FreeStack(actor, object).value_or(0), 1, nullptr, false, false,
        false, true, false);
}

void Report(const std::string& message)
{
    spdlog::info("left hand: player -> {}", message);
    RE::SendHUDMessage::ShowHUDMessage(message.c_str(), nullptr, false, false);
}

class KeyUser final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event && event->eventType == RE::INPUT_EVENT_TYPE::kButton ? event->As<RE::ButtonEvent>() : nullptr;
        static const RE::BSFixedString pipboy("PipboyMenu");
        const auto* ui = RE::UI::GetSingleton();
        // The key only designates in the Pip-Boy (user 2026-11-14: "no more pressing G outside menus").
        if (!button || event->device != RE::INPUT_DEVICE::kKeyboard || !ui || !ui->GetMenuOpen(pipboy)) return false;
        std::scoped_lock guard(keysLock);
        return std::ranges::find(keys, static_cast<std::uint32_t>(button->GetBSButtonCode())) != keys.end();
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        // Fusion HUD reads no key of a provider hint, so the key's press designates the selected row here.
        if (event->QJustPressed()) PressPipboyOffhand();
    }
};
KeyUser keyUser;

std::string_view Name(const RE::TESForm& item)
{
    const auto name = RE::TESFullName::GetFullName(item);
    return name.empty() ? "it" : name;
}

// Puts `item` in the player's left hand, replacing what it holds: the first offhand rule with a toggle of its own,
// else the first Rule pick that equips. Null `item`: a consumer without offhand rules picks on its own.
void Draw(RE::Actor& player, const RE::TESForm* item)
{
    for (const auto& rule : offhandRules)
        if (item && rule.toggle && rule.takes(player, item)) return rule.toggle(player, item);
    // Equip leaves the old left weapon worn: a third worn weapon the engine later threw out, 3D and all, and the
    // repair put the old one back (user, 2026-11-14, Baton -> Baseball Bat).
    if (const auto* held = Equipped(player, kLeftIndex).object; held && held != item) Unequip(player, true);
    for (const auto& rule : rules) {
        const auto pick = rule.pick(player);
        if (!pick.object) continue;
        if (Equip(player, pick.object, pick.stackID)) {
            if (rule.equipped) rule.equipped(player, pick);
            Report(std::format("Left hand: {}", RE::TESFullName::GetFullName(*pick.object)));
            return;
        }
    }
    Report(item ? std::format("Left hand: {} does not go with what the right hand holds", Name(*item))
                : std::string("Left hand: carry a second weapon that goes with the one you hold"));
}

}  // namespace

bool Available()
{
    static const bool found = [] {
        auto* data = RE::TESDataHandler::GetSingleton();
        rightSlot = data ? forms::LookupForm<RE::BGSEquipSlot>(0x013F42, "Fallout4.esm") : nullptr;
        leftSlot = data ? forms::LookupForm<RE::BGSEquipSlot>(0x013F43, "Fallout4.esm") : nullptr;
        if (!rightSlot || !leftSlot) spdlog::error("left hand: FO4's RightHand / LeftHand equip slots are missing; the left hand is off");
        return rightSlot && leftSlot;
    }();
    return found;
}

RE::BGSObjectInstance Equipped(RE::Actor& actor, std::uint32_t index)
{
    RE::BGSObjectInstance item{ nullptr, nullptr };
    if (actor.currentProcess) actor.GetEquippedItem(&item, RE::BGSEquipIndex{ index });
    return item;
}

bool Displaced(RE::Actor& actor)
{
    return displaced.contains(actor.GetFormID());
}

bool Has3D(RE::Actor& actor)
{
    const auto& biped = actor.GetBiped(false);
    const auto* object = biped ? biped->GetBipObject(static_cast<RE::BIPED_OBJECT>(kShieldObject)) : nullptr;
    return object && Weapon(object->parent.object);
}

std::optional<std::uint32_t> FreeStack(RE::Actor& actor, const RE::TESBoundObject* object)
{
    auto* list = actor.inventoryList;
    if (!list) return std::nullopt;
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
    for (const auto& item : list->data) {
        if (item.object != object) continue;
        std::uint32_t stackID = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
            if (!stack->IsEquipped() || stack->GetCount() > 1) return stackID;
    }
    return std::nullopt;
}

bool Equip(RE::Actor& actor, RE::TESBoundObject* object, std::uint32_t stackID)
{
    if (!object || !Available() || !HumanSlots(actor.race)) return false;
    RecordRightSlot(actor, true);
    // ActorEquipManager::Equip drops the requested slot when the race has flags2 bit 19 (CanUseCrippledLimbs; HumanRace
    // has it) and equips the weapon's own slot, i.e. index 0 again. Cleared for this call only; the rest of the chain
    // (SetEquippedItem, AddWornItem, the stack split) follows the slot.
    constexpr std::uint32_t kCanUseCrippledLimbs = 1U << 19;
    auto& raceFlags = actor.race->data.flags2;
    const bool crippleFlag = raceFlags & kCanUseCrippledLimbs;
    raceFlags &= ~kCanUseCrippledLimbs;
    // A one-hand slot equip makes the engine equip the player's last one-hand items again (ActorEquipManager::Equip,
    // RestoreLastOneHandItem; the engine clears the list on that equip anyway). After a two-handed right weapon
    // displaced both hands, putting the left one back returned the old right weapon over it (user, 2026-11-14: a Pip-Boy
    // assault rifle stayed the 10mm).
    if (IsPlayer(actor)) static_cast<RE::PlayerCharacter&>(actor).lastOneHandItems.clear();
    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, { object, nullptr }, stackID, 1, leftSlot, false, false, true, true, false);
    if (crippleFlag) raceFlags |= kCanUseCrippledLimbs;
    // Read back, not EquipObject's return: an equip that lands in the right hand also reports success.
    const bool held = Equipped(actor, kLeftIndex).object == object;
    if (!held) RecordRightSlot(actor, false);
    else displaced.erase(actor.GetFormID());
    spdlog::info("left hand: {:08X} <- {:08X} stack {} ({}); {}", actor.GetFormID(), object->GetFormID(), stackID, held ? "ok" : "refused", Hands(actor));
    return held;
}

void Unequip(RE::Actor& actor, bool takenOver)
{
    auto* data = Available() && actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
    if (!data) return;
    std::optional<RE::EquippedItem> left;
    {
        RE::BSAutoLock guard(data->equippedItemsLock);
        for (const auto& item : data->equippedItems)
            if (item.equipIndex.index == kLeftIndex) left = item;
    }
    if (!left) return;
    // Actor::UnequipObject looks the worn stack up by BGSEquipType::GetEquipSlotIndex(item, slot). A weapon's own equip
    // type has no index for LeftHand: the lookup fails and the unequip stops after clearing index 1, with the 3D and the
    // stack's worn flag left behind (in game 2026-11-11, 1.11.240). Naming the stack skips the lookup. With the same form
    // in the right hand the one stack and its one worn flag serve both hands, so that case keeps the short unequip and
    // Maintain takes the 3D. The full unequip's 3D removal is queued and empties the shield biped object whatever holds
    // it by then, so a taken-over left weapon gets the short unequip too: its worn flag is cleared first, its 3D now.
    // A shield's own equip type finds its stack, so it always takes the full unequip.
    const bool weapon = Weapon(left->item.object);
    const bool sameForm = Equipped(actor, kRightIndex).object == left->item.object;
    const auto stackID = weapon && (sameForm || takenOver) ? kAnyStack : EquippedStack(actor, left->item.object);
    if (weapon && takenOver && !sameForm) ClearWornFlag(actor, left->item.object);
    ownUnequip = true;
    RE::ActorEquipManager::GetSingleton()->UnequipObject(&actor, &left->item, 1, leftSlot, stackID, false, true, false, true, nullptr);
    ownUnequip = false;
    if (takenOver && Has3D(actor)) Remove3D(actor, false);
    if (!takenOver) RecordRightSlot(actor, false);
    lastLeft.erase(actor.GetFormID());
    displaced.erase(actor.GetFormID());
    spdlog::info("left hand: {:08X} emptied ({:08X}, stack {:#x}{}); {}", actor.GetFormID(), left->item.object->GetFormID(), stackID,
        takenOver ? ", taken over" : "", Hands(actor));
}

namespace {
using UnequipFn = bool (*)(RE::ActorEquipManager*, RE::Actor*, const RE::BGSObjectInstance*, std::uint32_t, const RE::BGSEquipSlot*,
    std::uint32_t, bool, bool, bool, bool, const RE::BGSEquipSlot*);
UnequipFn originalUnequip{};
using UnequipItemFn = void (*)(RE::ActorEquipManager*, RE::Actor*, const RE::EquippedItem*, bool);
UnequipItemFn originalUnequipItem{};

// The engine's unequip of the left weapon, by either entry, goes through the left hand's own unequip.
bool Redirected(RE::Actor* actor, const RE::TESForm* object, bool namesLeftSlot)
{
    if (ownUnequip || !actor || !object || !Weapon(object) || !actor->currentProcess) return false;
    const bool leftHolds = Equipped(*actor, kLeftIndex).object == object;
    if (!RedirectsUnequip(leftHolds, Equipped(*actor, kRightIndex).object == object, namesLeftSlot)) return false;
    spdlog::info("left hand: {:08X} engine unequip of {:08X}; through the left hand", actor->GetFormID(), object->GetFormID());
    Unequip(*actor);
    return true;
}

// The Pip-Boy's equip toggle on the left weapon comes here (index 1 named): the engine's full unequip removed the right
// weapon's geometry with it, so the main gun went invisible (user, 2026-11-14).
void UnequipItem(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::EquippedItem* item, bool queue)
{
    if (item && item->equipIndex.index == kLeftIndex && Redirected(actor, item->item.object, false)) return;
    originalUnequipItem(manager, actor, item, queue);
}

bool UnequipObject(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::BGSObjectInstance* object, std::uint32_t number,
    const RE::BGSEquipSlot* slot, std::uint32_t stackID, bool queue, bool force, bool sounds, bool now, const RE::BGSEquipSlot* replaced)
{
    if (object && Redirected(actor, object->object, slot == leftSlot)) return true;
    return originalUnequip(manager, actor, object, number, slot, stackID, queue, force, sounds, now, replaced);
}

using DetachModParentsFn = void (*)(RE::NiPointer<RE::NiAVObject>*, RE::NiNode*);
DetachModParentsFn originalDetachModParents{};

// BipedAnim::RemovePart takes a removed part's mod attach points (P-Barrel...) off the first node of that name in the
// actor's whole skeleton. With a weapon in each hand that can be the other weapon's: replacing the left 10mm took the
// right missile launcher's barrel and its ProjectileNode (in game 2026-12-02). A weapon's mod nodes sit in its own
// clone, so a weapon's search stays there. `part` is &BIPOBJECT::partClone.
void DetachModParents(RE::NiPointer<RE::NiAVObject>* part, RE::NiNode* root)
{
    const auto* object = reinterpret_cast<const RE::BIPOBJECT*>(reinterpret_cast<const std::byte*>(part) - offsetof(RE::BIPOBJECT, partClone));
    auto* own = part && *part && Weapon(object->parent.object) ? (*part)->IsNode() : nullptr;
    originalDetachModParents(part, own ? own : root);
}

void HookDetachModParents()
{
    const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
    const bool og = version == REL::Version(1, 10, 163, 0);
    const auto site = REL::Relocation<std::uintptr_t>{ ids::AnimationBridge::RemovePart }.address() +
                      (og ? ids::LeftHand::kRemovePartDetachCallOg : ids::LeftHand::kRemovePartDetachCallAe);
    const auto target = REL::Relocation<std::uintptr_t>{ ids::LeftHand::DetachParentsAddedByNode }.address();
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(site);
    std::int32_t displacement{};
    std::memcpy(&displacement, bytes + 1, sizeof(displacement));
    if (bytes[0] != 0xE8 || site + 5 + displacement != target)
        return spdlog::warn("left hand: BipedAnim::RemovePart does not call DetachParentsAddedByNode at {:X}; a left weapon's removal may "
                            "still take same-named parts off the right one", site);
    static REL::Trampoline trampoline{ "FusionFramework_LeftHandDetach" };
    trampoline.create(16);
    originalDetachModParents = reinterpret_cast<DetachModParentsFn>(trampoline.write_call<5>(site, &DetachModParents));
    spdlog::info("left hand: a removed weapon's mod parts are detached from its own 3D only");
}

void HookUnequip()
{
    static const bool installed = [] {
        HookDetachModParents();
        const hooks::Hook list[]{
            { RE::ID::ActorEquipManager::UnequipObject, reinterpret_cast<void*>(&UnequipObject), reinterpret_cast<void**>(&originalUnequip) },
            { RE::ID::ActorEquipManager::UnequipItem, reinterpret_cast<void*>(&UnequipItem), reinterpret_cast<void**>(&originalUnequipItem) },
        };
        return hooks::Install(list, "left hand unequip");
    }();
    (void)installed;
}
}  // namespace

void Maintain(RE::Actor& actor)
{
    if (!Available()) return;
    const auto id = actor.GetFormID();
    const auto now = Clock::now();
    const auto* left = Equipped(actor, kLeftIndex).object;
    const auto* right = Equipped(actor, kRightIndex).object;
    const bool has3D = Has3D(actor);
    if (auto& seen = seenHands[id]; seen != std::pair{ left, right }) {
        seen = { left, right };
        spdlog::info("left hand: {:08X} hands now: {}{}", id, Hands(actor), has3D ? "left 3D" : "no left 3D");
    }

    // The engine took the left weapon out itself (the right hand got an item whose slot conflicts, or a shield took
    // index 1): that unequip leaves the stack's worn flag behind, which makes the old left weapon the right hand's item,
    // or a worn item in no hand.
    if (const auto last = lastLeft.find(id); last != lastLeft.end() && last->second != left) {
        const auto* was = lastRight[id];
        if (last->second == right && was && was != right) {
            EquipDefault(actor, was);
            spdlog::info("left hand: {:08X} displaced left weapon took the right hand; {:08X} equipped there again", id, was->GetFormID());
        } else if (last->second != right && EquippedStack(actor, last->second) != kAnyStack) {
            ClearWornFlag(actor, last->second);
            spdlog::info("left hand: {:08X} left weapon {:08X} displaced; worn flag cleared", id, last->second->GetFormID());
        }
        if (!left) displaced.insert(id);
        lastLeft.erase(last);
    }
    // Remembered while the left weapon's 3D is in place: the hands as their owner set them.
    if (Weapon(left) && has3D) {
        lastLeft[id] = left;
        lastRight[id] = right;
    }

    // 3D still in the shield biped object after index 1 emptied (the short unequip, or a queued removal that never came).
    if (has3D && !Weapon(left)) {
        if (const auto [since, fresh] = stale.try_emplace(id, now); !fresh && now - since->second >= kSettle) {
            stale.erase(since);
            Remove3D(actor, true);
            spdlog::info("left hand: {:08X} left weapon 3D outlived its equip; removed", id);
        }
    } else {
        stale.erase(id);
    }

    // The engine's biped rebuild (any armor change) drops the left weapon's 3D and leaves it equipped: equip it again,
    // once per loss.
    if (Weapon(left) && !has3D) {
        if (const auto [since, fresh] = lost.try_emplace(id, now); !fresh && now - since->second > kSettle && reattached.insert(id).second) {
            spdlog::info("left hand: {:08X} left weapon {:08X} lost its 3D; equipping it again", id, left->GetFormID());
            // With different weapons in the hands the rebuild also makes the left one the right hand's item (its worn
            // flag names index 0): the right hand gets its weapon back first.
            if (const auto* was = lastRight[id]; right == left && was && was != right) EquipDefault(actor, was);
            auto* object = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(left));
            Unequip(actor, true);
            if (const auto stack = FreeStack(actor, object)) Equip(actor, object, *stack);
        }
    } else {
        lost.erase(id);
        reattached.erase(id);
    }

    SyncCull(actor);
}

void SyncCull(RE::Actor& actor)
{
    // Also after a left equip that left no left weapon: its cull hides the right one all the same.
    ClearStuckSwitchCull(actor);
    if (Has3D(actor)) FollowRightCull(actor);
}

void SetFiringIndex(std::uint32_t index) { firingIndex = index; }
std::uint32_t FiringIndex() { return firingIndex; }

namespace {
using AttackFn = void (*)(void*, const RE::ButtonEvent*);
AttackFn originalLeftAttack{};
detail::Ordered<AttackHandler> attackHandlers;

void LeftAttack(void* handler, const RE::ButtonEvent* event)
{
    bool handled{};
    attackHandlers.ForEach([&](AttackHandler attack) { handled = handled || attack(event); });
    if (!handled) originalLeftAttack(handler, event);
}
}  // namespace

bool AddAttackHandler(int order, AttackHandler handler)
{
    if (!handler) return false;
    static const bool installed = hooks::Install(
        { ids::LeftHand::HandleLeftAttack, reinterpret_cast<void*>(&LeftAttack), reinterpret_cast<void**>(&originalLeftAttack) },
        "left attack");
    if (!installed) return false;
    attackHandlers.Add(order, handler);
    return true;
}

void AddRule(const Rule& rule)
{
    if (!rule.pick) return;
    rules.push_back(rule);
    HookUnequip();
}

void AddKey(std::uint32_t virtualKey)
{
    if (!virtualKey) return;
    std::scoped_lock guard(keysLock);
    if (std::ranges::find(keys, virtualKey) != keys.end()) return;
    // Callers run at kGameDataReady, on a loader thread while the title menu walks the handlers.
    if (keys.empty()) input::Register(&keyUser);
    keys.push_back(virtualKey);
}

void Toggle()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Available()) return;
    // The equipped item, not the biped: the left weapon's 3D outlives the unequip for a moment.
    if (const auto* held = Equipped(*player, kLeftIndex).object) {
        // A hand spell sits at index 1 too: the rule that takes the held item empties the hand its own way.
        for (const auto& rule : offhandRules)
            if (rule.toggle && rule.takes(*player, held)) return rule.toggle(*player, held);
        Unequip(*player);
        Report("Left hand emptied");
        return;
    }
    const auto* item = offhand.load();
    if (!item && !offhandRules.empty()) return Report(std::format("No offhand: select one in the Pip-Boy ({})", KeyCap()));
    Draw(*player, item);
}

void AddOffhandRule(const OffhandRule& rule)
{
    if (!rule.takes) return;
    offhandRules.push_back(rule);
    if (offhandRules.size() == 1) RegisterOffhandHud();
}

bool Takes(const RE::TESForm* item)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return item && player && std::ranges::any_of(offhandRules, [&](const OffhandRule& rule) { return rule.takes(*player, item); });
}

const RE::TESForm* Offhand()
{
    return offhand.load();
}

void Designate(const RE::TESForm* item)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Takes(item)) return;
    const bool held = Equipped(*player, kLeftIndex).object == item;
    if (PressClears(offhand.load() == item, held)) {
        offhand = nullptr;
        Unequip(*player);
        return Report(std::format("Offhand cleared: {}", Name(*item)));
    }
    offhand = item;
    Report(std::format("Offhand: {}", Name(*item)));
    if (!held) Draw(*player, item);
}

std::string KeyCap()
{
    char name[32]{};
    const auto scan = MapVirtualKeyA(Key(), MAPVK_VK_TO_VSC);
    return scan && GetKeyNameTextA(static_cast<LONG>(scan << 16), name, sizeof(name)) ? name : "the left-hand key";
}

std::uint32_t Key()
{
    std::scoped_lock guard(keysLock);
    return keys.empty() ? 0 : keys.front();
}
}  // namespace fusionframework::lefthand
