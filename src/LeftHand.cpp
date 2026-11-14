#include "fusionframework/Game.h"
#include "fusionframework/LeftHand.h"
#include "fusionframework/LeftHandRules.h"

#include "GameIDs.h"

#include <chrono>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Moved from Northern Fables' DualWield.cpp (in game there since 2026-11) and B21_DualWield's LeftHand.cpp.
namespace fusionframework::lefthand {
namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kShieldObject = 29;  // HumanRace DATA ShieldBipedObject: where a weapon at index 1 goes
constexpr auto kSettle = std::chrono::milliseconds(500);
constexpr std::uint32_t kAnyStack = 0xFFFFFFFF;  // the engine's "look the worn stack up"

RE::BGSEquipSlot* rightSlot{};
RE::BGSEquipSlot* leftSlot{};
// Game thread only.
std::unordered_map<std::uint32_t, Clock::time_point> stale, lost;
std::unordered_set<std::uint32_t> reattached;
std::unordered_map<std::uint32_t, const RE::TESForm*> lastLeft, lastRight;
// The hands Maintain last logged, per actor.
std::unordered_map<std::uint32_t, std::pair<const RE::TESForm*, const RE::TESForm*>> seenHands;
std::vector<Rule> rules;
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

class Key final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event && event->eventType == RE::INPUT_EVENT_TYPE::kButton ? event->As<RE::ButtonEvent>() : nullptr;
        if (!button || event->device != RE::INPUT_DEVICE::kKeyboard) return false;
        std::scoped_lock guard(keysLock);
        return std::ranges::find(keys, static_cast<std::uint32_t>(button->GetBSButtonCode())) != keys.end();
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        const auto* ui = RE::UI::GetSingleton();
        if (event->QJustPressed() && ui && !ui->GameIsPaused()) F4SE::GetTaskInterface()->AddTask([] { Toggle(); });
    }
};
Key keyUser;

}  // namespace

bool Available()
{
    static const bool found = [] {
        auto* data = RE::TESDataHandler::GetSingleton();
        rightSlot = data ? data->LookupForm<RE::BGSEquipSlot>(0x013F42, "Fallout4.esm") : nullptr;
        leftSlot = data ? data->LookupForm<RE::BGSEquipSlot>(0x013F43, "Fallout4.esm") : nullptr;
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
    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, { object, nullptr }, stackID, 1, leftSlot, false, false, true, true, false);
    if (crippleFlag) raceFlags |= kCanUseCrippledLimbs;
    // Read back, not EquipObject's return: an equip that lands in the right hand also reports success.
    const bool held = Equipped(actor, kLeftIndex).object == object;
    if (!held) RecordRightSlot(actor, false);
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
    RE::ActorEquipManager::GetSingleton()->UnequipObject(&actor, &left->item, 1, leftSlot, stackID, false, true, false, true, nullptr);
    if (takenOver && Has3D(actor)) Remove3D(actor, false);
    if (!takenOver) RecordRightSlot(actor, false);
    lastLeft.erase(actor.GetFormID());
    spdlog::info("left hand: {:08X} emptied ({:08X}, stack {:#x}{}); {}", actor.GetFormID(), left->item.object->GetFormID(), stackID,
        takenOver ? ", taken over" : "", Hands(actor));
}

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

void AddRule(const Rule& rule)
{
    if (rule.pick) rules.push_back(rule);
}

void AddKey(std::uint32_t virtualKey)
{
    if (!virtualKey) return;
    std::scoped_lock guard(keysLock);
    if (std::ranges::find(keys, virtualKey) != keys.end()) return;
    if (auto* controls = keys.empty() ? RE::MenuControls::GetSingleton() : nullptr) controls->handlers.push_back(&keyUser);
    keys.push_back(virtualKey);
}

void Toggle()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Available()) return;
    // The equipped item, not the biped: the left weapon's 3D outlives the unequip for a moment.
    if (Equipped(*player, kLeftIndex).object) {
        Unequip(*player);
        Report("Left hand emptied");
        return;
    }
    for (const auto& rule : rules) {
        const auto pick = rule.pick(*player);
        if (!pick.object) continue;
        if (Equip(*player, pick.object, pick.stackID)) {
            if (rule.equipped) rule.equipped(*player, pick);
            Report(std::format("Left hand: {}", RE::TESFullName::GetFullName(*pick.object)));
            return;
        }
    }
    Report("Left hand: carry a second weapon that goes with the one you hold");
}
}  // namespace fusionframework::lefthand
