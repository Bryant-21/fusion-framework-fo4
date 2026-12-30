#include "fusionframework/Game.h"
#include "fusionframework/ItemInstance.h"
#include "HandStacksGame.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/LeftHand.h"
#include "fusionframework/LeftHandRules.h"

#include "GameIDs.h"
#include "LeftAttackStub.h"
#include "Ordered.h"
#include "fusionframework/InputHandlers.h"
#include "fusionframework/Translations.h"
#include "fusionui/Keybindings.h"
#include "fusionui/fo4/MenuRefs.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionframework::lefthand {
void RegisterOffhandHud();
void RegisterHotkeys();
void PressPipboyOffhand();
// OffhandHud.cpp: `stackID` is the selected row's stack.
void Designate(const RE::TESForm* item, std::uint32_t stackID);
std::string KeyCap();
namespace {

using Clock = std::chrono::steady_clock;
using Instance = RE::BSTSmartPointer<RE::TBO_InstanceData>;
// What a hand holds, down to the copy.
struct Hand {
    const RE::TESForm* form{};
    Instance instance;
    bool operator==(const Hand& other) const { return form == other.form && instance.get() == other.instance.get(); }
};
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
std::unordered_map<std::uint32_t, Hand> lastLeft, lastRight;
std::unordered_map<std::uint32_t, std::pair<const RE::TESForm*, const RE::TESForm*>> seenHands;
std::vector<Rule> rules;
std::vector<OffhandRule> offhandRules;
// Written on the game thread, read by Fusion HUD's UI thread.
std::atomic<const RE::TESForm*> offhand{};
// Which of the form's copies the offhand is. `known` is false for an offhand that has no inventory row (a spell).
struct OffhandCopy {
    bool known{};
    Instance instance;
    std::vector<std::uint64_t> mods;
    // Every stack of its row when it was picked. Two alike are one row, but two stacks once a hand holds one of them.
    std::vector<Instance> row;
    handstacks::Saved identity;
    std::vector<handstacks::Key> copies;
};
std::mutex copyLock;
OffhandCopy offhandCopy;
thread_local std::uint32_t firingIndex{};
// The hotkeys' defaults: the first key a mod names, and the pad button a mod last chose.
std::atomic<std::uint32_t> defaultKey{};
std::atomic<PadButton> padButton{ PadButton{ static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kLShoulder) } };
std::atomic<bool> notices{ true };
constexpr const char* kProvider = "FusionFramework";
constexpr int kViewKey = 271;  // Hotkey code
// The game saves no left hand: a weapon worn there loads into the right hand. The offhand goes in the co-save and back
// into the left hand once the loaded game settles.
constexpr std::uint32_t kSaveTag = 'LHND', kSaveVersion = 1, kIdentityTag = 'LHID';
bool drawAfterLoad{};
std::optional<Clock::time_point> loadSettling, verifyLoad;
bool retriedModel{};

void CancelLoad()
{
    drawAfterLoad = false;
    retriedModel = false;
    loadSettling.reset();
    verifyLoad.reset();
}
// Left weapons whose worn flag is off while the game writes its save (BeforeSave).
struct Unworn {
    RE::Actor* actor{};
    const RE::TESForm* form{};
    RE::BSTSmartPointer<RE::BGSInventoryItem::Stack> stack;
    std::uint16_t flags{};
};
std::vector<Unworn> unworn;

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

RE::BGSEquipSlot* OwnSlot(const RE::BGSObjectInstance& item)
{
    const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon) return nullptr;
    const auto* data = static_cast<const RE::TESObjectWEAP::InstanceData*>(item.instanceData.get());
    return data ? data->equipSlot : weapon->weaponData.equipSlot;
}

// FO4 guns equip as BothHandsLeftOptional (04334D: RightHand + optional LeftHand), which conflicts with LeftHand
// (BGSEquipSlot::CheckForSlotConflict): a left equip takes the right gun out. While the left hand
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

Instance InstanceOf(const RE::BGSInventoryItem::Stack& stack)
{
    const auto* extra = stack.extra ? stack.extra->GetByType<RE::ExtraInstanceData>() : nullptr;
    return extra ? extra->data : Instance{};
}

std::vector<std::uint64_t> ModsOf(const RE::BGSInventoryItem::Stack& stack)
{
    std::vector<std::uint64_t> mods;
    const auto* extra = stack.extra ? stack.extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
    if (!extra || !extra->values) return mods;
    for (const auto& mod : extra->GetIndexData())
        mods.push_back(std::uint64_t{ mod.objectID } << 24 | std::uint64_t{ mod.index } << 16 | std::uint64_t{ mod.rank } << 8 | mod.disabled);
    std::ranges::sort(mods);
    return mods;
}

// One row in the Pip-Boy, by the game's own test.
bool SameRow(const RE::BGSInventoryItem::Stack& one, const RE::BGSInventoryItem::Stack& other)
{
    auto *first = one.extra.get(), *second = other.extra.get();
    if (first == second) return true;
    if (!first || !second) return ModsOf(one) == ModsOf(other);
    static REL::Relocation<bool (*)(RE::ExtraDataList*, const RE::ExtraDataList*)> differ{ ids::LeftHand::CompareListForUI };
    return !differ(first, second);
}

using handstacks::Identify;

struct Worn {
    std::vector<handstacks::Key> keys;
    std::vector<std::uint32_t> indices;
    std::vector<Instance> instances;
    std::vector<float> health;
    handstacks::Key requested;
};

Worn WornCopies(RE::Actor& actor, const RE::TESForm* form, std::uint32_t requested = kAnyStack)
{
    Worn result;
    auto* list = actor.inventoryList;
    if (!list) return result;
    RE::BSAutoReadLock lock{list->rwLock};
    for (const auto& item : list->data) {
        if (item.object != form) continue;
        std::uint32_t i{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++i) {
            if (!stack->count) continue;
            if (i == requested) result.requested = Identify(*stack);
            if (!stack->IsEquipped()) continue;
            result.keys.push_back(Identify(*stack));
            result.indices.push_back(i);
            result.instances.push_back(InstanceOf(*stack));
            result.health.push_back(itemrules::InstanceHealth(stack->extra.get()));
        }
    }
    return result;
}

void BindLeft(RE::Actor& actor, const RE::TESForm* form, const Worn& before)
{
    const auto after = WornCopies(actor, form);
    const auto held = Equipped(actor, kLeftIndex);
    auto index = handstacks::Unique(after.instances.size(), [&](auto i) {
        return after.instances[i].get() == held.instanceData.get();
    });
    if (!index) index = handstacks::EquippedLeft(before.requested, before.keys, after.keys);
    const bool twins = Equipped(actor, kRightIndex).object == form;
    if (after.keys.size() > 2 || handstacks::MissingLeft(twins, after.keys.size()))
        index.reset();
    handstacks::Binding pair;
    if (index) {
        pair.left = after.keys[*index];
        if (after.keys.size() == 2) pair.right = after.keys[1 - *index];
    }
    handstacks::Remember(actor.GetFormID(), form, pair);
    if (after.keys.size() == 2 && index)
        spdlog::info("left hand: {:08X} twins {:08X} worn=2 left={} health={:.6f} right={} health={:.6f}", actor.GetFormID(),
            form->GetFormID(), after.indices[*index], after.health[*index], after.indices[1 - *index], after.health[1 - *index]);
    else if (twins)
        spdlog::warn("left hand: {:08X} twins {:08X} worn={} unbound", actor.GetFormID(), form->GetFormID(), after.keys.size());
}

// The worn stack of this very copy: each hand can hold its own copy of one form.
std::uint32_t EquippedStack(RE::Actor& actor, const Hand& hand)
{
    auto* list = actor.inventoryList;
    if (!list) return kAnyStack;
    const auto pair = handstacks::Lookup(actor.GetFormID(), hand.form);
    if (pair.left.stack) {
        const auto worn = WornCopies(actor, hand.form);
        if (const auto left = pair.Left(worn.keys)) return worn.indices[*left];
        if (worn.keys.size() != 1 || Equipped(actor, kRightIndex).object == hand.form) return kAnyStack;
        if (worn.instances.front().get() == hand.instance.get()) return worn.indices.front();
        return kAnyStack;
    }
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
    for (const auto& item : list->data) {
        if (item.object != hand.form) continue;
        std::uint32_t stackID = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
            if (stack->IsEquipped() && InstanceOf(*stack).get() == hand.instance.get()) return stackID;
    }
    return kAnyStack;
}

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

struct FindWornCopy final : RE::BGSInventoryItem::StackDataCompareFunctor {
    FindWornCopy(const RE::TBO_InstanceData* copy, handstacks::Key target) : target_(target), copy_(copy) {}
    bool CompareData(const RE::BGSInventoryItem::Stack& stack) override
    {
        return stack.IsEquipped() && (target_.stack ? target_.Same(Identify(stack)) : InstanceOf(stack).get() == copy_);
    }
    handstacks::Key target_;
    const RE::TBO_InstanceData* copy_;
};

// A shared stack must keep its worn flag for the right hand.
std::optional<handstacks::Key> UnwearTarget(RE::Actor& actor, const Hand& hand, bool sameHand)
{
    const auto pair = handstacks::Lookup(actor.GetFormID(), hand.form);
    if (!pair.left.stack && !sameHand) {
        if (Equipped(actor, kRightIndex).object == hand.form && WornCopies(actor, hand.form).keys.size() < 2)
            return std::nullopt;
        return handstacks::Key{};
    }
    const auto worn = WornCopies(actor, hand.form);
    if (worn.keys.size() == 1) {
        if (sameHand || Equipped(actor, kRightIndex).object == hand.form) return std::nullopt;
        if (worn.instances.front().get() == hand.instance.get()) return worn.keys.front();
    }
    if (auto left = pair.Left(worn.keys)) return worn.keys[*left];
    return std::nullopt;
}

void ClearWornFlag(RE::Actor& actor, const Hand& hand, bool sameHand)
{
    auto target = UnwearTarget(actor, hand, sameHand);
    if (!target) return;
    FindWornCopy worn{ hand.instance.get(), *target };
    ClearWorn clear;
    actor.FindAndWriteStackDataForInventoryItem(static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(hand.form)), worn, clear);
}

void Remove3D(RE::Actor& actor, bool queue)
{
    static REL::Relocation<void (*)(RE::BipedAnim*, RE::BIPED_OBJECT, bool)> removeWeapon{ ids::LeftHand::RemoveBipedWeapon };
    for (const bool firstPerson : { false, true }) {
        const auto& biped = actor.GetBiped(firstPerson);
        if (biped && (!firstPerson || IsPlayer(actor))) removeWeapon(biped.get(), static_cast<RE::BIPED_OBJECT>(kShieldObject), queue);
    }
}

bool Free(const RE::BGSInventoryItem::Stack& stack)
{
    return !stack.IsEquipped() || stack.GetCount() > 1;
}

// The free stack of the copy a hand held, else FreeStack's.
std::optional<std::uint32_t> FreeStackOf(RE::Actor& actor, const Hand& hand)
{
    if (auto* list = hand.instance ? actor.inventoryList : nullptr) {
        RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
        for (const auto& item : list->data) {
            if (item.object != hand.form) continue;
            std::uint32_t stackID = 0;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
                if (Free(*stack) && InstanceOf(*stack).get() == hand.instance.get()) return stackID;
        }
    }
    return FreeStack(actor, static_cast<const RE::TESBoundObject*>(hand.form));
}

Hand HandOf(RE::Actor& actor, std::uint32_t index)
{
    const auto item = Equipped(actor, index);
    return { item.object, item.instanceData };
}

// The left hand's weapon as the inventory has it worn. When one of two alike is dropped, the one that stays is
// worn, with other instance data than the hand's.
Hand WornLeft(RE::Actor& actor, Hand hand)
{
    if (HandOf(actor, kRightIndex).form == hand.form || EquippedStack(actor, hand) != kAnyStack) return hand;
    const auto worn = WornCopies(actor, hand.form);
    if (worn.keys.size() != 1) return hand;
    // Dropping a duplicate can replace the inventory instance without changing the equip index.
    if (HandOf(actor, kLeftIndex).form == hand.form)
        handstacks::Remember(actor.GetFormID(), hand.form, {worn.keys.front(), {}});
    return { hand.form, worn.instances.front() };
}

OffhandCopy CopyAt(RE::Actor& actor, const RE::TESForm* object, std::uint32_t stackID)
{
    auto* list = stackID != kAnyStack ? actor.inventoryList : nullptr;
    if (!list) return {};
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
    for (const auto& item : list->data) {
        if (item.object != object) continue;
        std::uint32_t index = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
            if (index != stackID) continue;
            OffhandCopy copy{ true, InstanceOf(*stack), ModsOf(*stack) };
            copy.identity = {Identify(*stack), itemrules::InstanceHealth(stack->extra.get())};
            for (auto* other = item.stackData.get(); other; other = other->nextStack.get()) {
                if (!SameRow(*stack, *other)) continue;
                copy.row.push_back(InstanceOf(*other));
                copy.copies.push_back(Identify(*other));
            }
            return copy;
        }
    }
    return {};
}

std::optional<std::uint32_t> StackOfCopy(RE::Actor& actor, const RE::TESForm* object, const OffhandCopy& copy)
{
    std::vector<OffhandStackFacts> stacks;
    std::vector<handstacks::Key> keys;
    std::vector<float> health;
    if (auto* list = actor.inventoryList) {
        RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
        for (const auto& item : list->data) {
            if (item.object != object) continue;
            std::vector<const RE::BGSInventoryItem::Stack*> picked;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
                if ((copy.instance && InstanceOf(*stack).get() == copy.instance.get()) || ModsOf(*stack) == copy.mods) picked.push_back(stack);
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                keys.push_back(Identify(*stack));
                health.push_back(itemrules::InstanceHealth(stack->extra.get()));
                stacks.push_back({ stack->count && Free(*stack), copy.instance && InstanceOf(*stack).get() == copy.instance.get(),
                    std::ranges::any_of(picked, [&](const auto* one) { return one == stack || SameRow(*one, *stack); }) });
            }
        }
    }
    if (!Weapon(object)) return OffhandStack(stacks);
    if (auto exact = handstacks::Find(keys, copy.identity.key); exact && stacks[*exact].free)
        return static_cast<std::uint32_t>(*exact);
    // Pip-Boy can name the first stack of a grouped row, including the gun in the right hand.
    std::vector<float> matching;
    std::vector<std::uint32_t> indices;
    for (std::uint32_t i = 0; i < stacks.size(); ++i) {
        if (!stacks[i].free || !stacks[i].sameMods) continue;
        if (copy.identity.key.uid && !handstacks::Find(copy.copies, keys[i])) continue;
        indices.push_back(i);
        matching.push_back(health[i]);
    }
    if (auto match = handstacks::Restore(matching, copy.identity.health)) return indices[*match];
    if (copy.identity.key.uid || !indices.empty()) return std::nullopt;
    return OffhandStack(stacks);
}

bool InRow(const OffhandCopy& copy, const Instance& instance)
{
    return std::ranges::any_of(copy.row, [&](const auto& one) { return one.get() == instance.get(); });
}

// The picked copy is the offhand already.
bool IsOffhand(const RE::TESForm* item, const OffhandCopy& copy)
{
    if (offhand.load() != item) return false;
    std::scoped_lock guard(copyLock);
    if (Weapon(item) && !copy.copies.empty() && offhandCopy.identity.key.stack)
        return handstacks::Find(copy.copies, offhandCopy.identity.key).has_value();
    return !copy.known || !offhandCopy.known || InRow(copy, offhandCopy.instance) || copy.mods == offhandCopy.mods;
}

constexpr std::size_t kLeftSpell = 0;  // Actor::selectedSpell, by casting source

bool LeftHolds(RE::Actor& actor, const RE::TESForm* item, const OffhandCopy& copy)
{
    // The engine records a spell in either hand at the right hand's equip index.
    if (item && item->Is(RE::ENUM_FORM_ID::kSPEL)) return actor.selectedSpell[kLeftSpell] == item;
    const auto left = HandOf(actor, kLeftIndex);
    if (left.form != item) return false;
    const auto key = handstacks::Lookup(actor.GetFormID(), item).left;
    if (key.stack && !copy.copies.empty()) return handstacks::Find(copy.copies, key).has_value();
    return !copy.known || InRow(copy, left.instance);
}

void RememberChoice(RE::Actor& actor, const RE::TESForm* object)
{
    if (!IsPlayer(actor) || !Weapon(object) || offhand.load() != object) return;
    const auto worn = WornCopies(actor, object);
    const auto left = handstacks::Lookup(actor.GetFormID(), object).Left(worn.keys);
    if (!left) return;
    auto copy = CopyAt(actor, object, worn.indices[*left]);
    if (!copy.identity.key.Same(worn.keys[*left])) return;
    std::scoped_lock guard(copyLock);
    offhandCopy = std::move(copy);
}

bool Attached(RE::Actor& actor, const RE::TESForm* form, bool firstPerson)
{
    const auto& biped = actor.GetBiped(firstPerson);
    const auto* part = biped ? biped->GetBipObject(static_cast<RE::BIPED_OBJECT>(kShieldObject)) : nullptr;
    return part && part->parent.object == form && part->partClone && part->partClone->parent;
}

void LogReload(RE::Actor& player, const RE::TESForm* object, const char* stage)
{
    const auto worn = WornCopies(player, object);
    const auto binding = handstacks::Lookup(player.GetFormID(), object);
    const auto left = binding.Twin(worn.keys, 1);
    const auto right = binding.Twin(worn.keys, 0);
    spdlog::info("left hand: reload {} {:08X} worn={} left={} health={:.6f} right={} health={:.6f} attached1P={} attached3P={} {}",
        stage, object->GetFormID(), worn.keys.size(), left ? worn.indices[*left] : kAnyStack, left ? worn.health[*left] : -1.0F,
        right ? worn.indices[*right] : kAnyStack, right ? worn.health[*right] : -1.0F,
        Attached(player, object, true), Attached(player, object, false), Hands(player));
}

struct ReloadTarget {
    std::uint32_t index;
    handstacks::Key right, left;
};

std::optional<ReloadTarget> FindReloadTarget(RE::Actor& player, const RE::TESForm* object, const OffhandCopy& copy)
{
    const auto right = Equipped(player, kRightIndex);
    if (!copy.known || !player.inventoryList || right.object != object) return std::nullopt;
    RE::BSAutoReadLock lock{player.inventoryList->rwLock};
    for (const auto& item : player.inventoryList->data) {
        if (item.object != object) continue;
        std::vector<handstacks::ReloadCopy> copies;
        std::vector<std::uint32_t> indices;
        handstacks::Key main;
        std::uint32_t i{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++i) {
            if (!stack->count) continue;
            const auto key = Identify(*stack);
            if (stack->IsEquipped()) {
                if (right.instanceData && item.GetInstanceData(i) != right.instanceData.get()) {
                    spdlog::warn("left hand: reload {:08X} right instance mismatch at stack {}", object->GetFormID(), i);
                    return std::nullopt;
                }
                main = key;
            }
            indices.push_back(i);
            copies.push_back({key, itemrules::InstanceHealth(stack->extra.get()), stack->IsEquipped(), ModsOf(*stack) == copy.mods});
        }
        if (auto target = handstacks::ReloadLeft(copies, copy.identity))
            return ReloadTarget{indices[*target], main, copies[*target].key};
    }
    return std::nullopt;
}

void RecoverChoice(RE::Actor& player, const RE::TESForm* object)
{
    if (!Weapon(object)) return;
    OffhandCopy copy;
    {
        std::scoped_lock guard(copyLock);
        copy = offhandCopy;
    }
    const auto worn = WornCopies(player, object);
    if (worn.keys.size() == 1 && Equipped(player, kRightIndex).object == object) {
        // A restored biped parent and equip index can both exist without the actual weapon or its worn stack.
        const auto target = FindReloadTarget(player, object, copy);
        if (!target) {
            spdlog::warn("left hand: reload {:08X} no unique free copy, saved health={:.6f} uid={}", object->GetFormID(),
                copy.identity.health.value_or(-1.0F), copy.identity.key.uid);
            return;
        }
        if (Equipped(player, kLeftIndex).object == object) Unequip(player, true);
        const auto current = FindReloadTarget(player, object, copy);
        if (Equipped(player, kLeftIndex).object || !current || !target->right.Same(current->right) || !target->left.Same(current->left)) {
            spdlog::warn("left hand: reload {:08X} hands or stacks changed during detach", object->GetFormID());
            return;
        }
        auto* weapon = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(object));
        const Pick pick{weapon, current->index};
        for (const auto& rule : rules) {
            const auto candidate = rule.pick(player);
            if (candidate.object != object || candidate.stackID != pick.stackID) continue;
            if (Equip(player, weapon, pick.stackID) && rule.equipped) rule.equipped(player, pick);
            return;
        }
        Equip(player, weapon, pick.stackID);
        return;
    }
    if (worn.keys.size() != 2 || handstacks::Lookup(player.GetFormID(), object).Twin(worn.keys, 1)) return;
    const auto held = Equipped(player, kLeftIndex);
    auto left = handstacks::Unique(worn.instances.size(), [&](auto i) {
        return worn.instances[i].get() == held.instanceData.get();
    });
    const auto& saved = copy.identity;
    if (!left) left = handstacks::Find(worn.keys, saved.key);
    if (!left && !saved.key.uid) left = handstacks::Restore(worn.health, saved.health);
    if (!left) {
        spdlog::warn("left hand: ambiguous loaded twins {:08X}; re-equip the offhand", object->GetFormID());
        return;
    }
    handstacks::Remember(player.GetFormID(), object, {worn.keys[*left], worn.keys[1 - *left]});
    RememberChoice(player, object);
}

void EquipDefault(RE::Actor& actor, const Hand& hand)
{
    auto* object = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(hand.form));
    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, { object, nullptr }, FreeStackOf(actor, hand).value_or(0), 1, nullptr, false, false,
        false, true, false);
}

void Report(const std::string& message)
{
    spdlog::info("left hand: player -> {}", message);
    if (notices) RE::SendHUDMessage::ShowHUDMessage(message.c_str(), nullptr, false, false);
}

class KeyUser final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event && event->eventType == RE::INPUT_EVENT_TYPE::kButton ? event->As<RE::ButtonEvent>() : nullptr;
        static const RE::BSFixedString pipboy("PipboyMenu");
        if (!button) return false;
        RegisterHotkeys();
        if (!fusionui::fo4::menurefs::IsOpen(pipboy)) return false;
        const auto code = static_cast<int>(button->idCode);
        const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, "OffhandKey");
        const auto held = [](int vk) { return (::GetAsyncKeyState(vk) & 0x8000) != 0; };
        return key && key == (event->device == RE::INPUT_DEVICE::kKeyboard ? code : event->device == RE::INPUT_DEVICE::kMouse ? 256 + code : 0) &&
               modifiers == ((held(VK_SHIFT) ? 1 : 0) | (held(VK_CONTROL) ? 2 : 0) | (held(VK_MENU) ? 4 : 0));
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        // Fusion HUD reads no key of a provider hint, so the key's press designates the selected row here.
        if (event->QJustPressed()) PressPipboyOffhand();
    }
};
KeyUser keyUser;

void ListenForKeys()
{
    // Callers run at kGameDataReady, on a loader thread while the title menu walks the handlers.
    static std::once_flag once;
    std::call_once(once, [] { input::Register(&keyUser); });
}

std::string_view Name(const RE::TESForm& item)
{
    const auto name = RE::TESFullName::GetFullName(item);
    return name.empty() ? "it" : name;
}

// Null `item`: a consumer without offhand rules picks on its own.
void Draw(RE::Actor& player, const RE::TESForm* item)
{
    OffhandCopy copy;
    if (item) {
        std::scoped_lock guard(copyLock);
        copy = offhandCopy;
    }
    // Before anything leaves the hand.
    if (copy.known && !LeftHolds(player, item, copy) && !StackOfCopy(player, item, copy))
        return Report(translations::Format("Left hand: the {} you picked is in the right hand or has changed", Name(*item)));
    // Another copy of the same weapon: a rule's own toggle would take it for the picked one and empty the hand.
    if (copy.known && Equipped(player, kLeftIndex).object == item && !LeftHolds(player, item, copy)) Unequip(player, true);
    for (const auto& rule : offhandRules)
        if (item && rule.toggle && rule.takes(player, item)) return rule.toggle(player, item);
    // Equip leaves the old left weapon worn; a third worn weapon the engine would later throw out, 3D and all.
    if (const auto* held = Equipped(player, kLeftIndex).object; held && held != item) Unequip(player, true);
    for (const auto& rule : rules) {
        const auto pick = rule.pick(player);
        if (!pick.object) continue;
        if (Equip(player, pick.object, pick.stackID)) {
            if (rule.equipped) rule.equipped(player, pick);
            Report(translations::Format("Left hand: {}", RE::TESFullName::GetFullName(*pick.object)));
            return;
        }
    }
    Report(item ? translations::Format("Left hand: {} does not go with what the right hand holds", Name(*item))
                : translations::Text("Left hand: carry a second weapon that goes with the one you hold"));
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
    if (IsPlayer(actor) && object == offhand.load()) {
        OffhandCopy copy;
        {
            std::scoped_lock guard(copyLock);
            copy = offhandCopy;
        }
        if (copy.known) return StackOfCopy(actor, object, copy);
    }
    RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> guard(list->rwLock);
    for (const auto& item : list->data) {
        if (item.object != object) continue;
        std::uint32_t stackID = 0;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++stackID)
            if (Free(*stack)) return stackID;
    }
    return std::nullopt;
}

bool Equip(RE::Actor& actor, RE::TESBoundObject* object, std::uint32_t stackID)
{
    if (!object || !Available() || !HumanSlots(actor.race)) return false;
    const auto before = WornCopies(actor, object, stackID);
    RecordRightSlot(actor, true);
    // ActorEquipManager::Equip drops the requested slot when the race has flags2 bit 19 (CanUseCrippledLimbs; HumanRace
    // has it) and equips the weapon's own slot, i.e. index 0 again. Cleared for this call only. The rest of the chain
    // (SetEquippedItem, AddWornItem, the stack split) follows the slot.
    constexpr std::uint32_t kCanUseCrippledLimbs = 1U << 19;
    auto& raceFlags = actor.race->data.flags2;
    const bool crippleFlag = raceFlags & kCanUseCrippledLimbs;
    raceFlags &= ~kCanUseCrippledLimbs;
    // A one-hand slot equip makes the engine equip the player's last one-hand items again (ActorEquipManager::Equip,
    // RestoreLastOneHandItem; the engine clears the list on that equip anyway). After a two-handed weapon displaced
    // both hands, that would put the old right weapon back over the left one.
    if (IsPlayer(actor)) static_cast<RE::PlayerCharacter&>(actor).lastOneHandItems.clear();
    RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, { object, nullptr }, stackID, 1, leftSlot, false, false, true, true, false);
    if (crippleFlag) raceFlags |= kCanUseCrippledLimbs;
    // Read back, not EquipObject's return: an equip that lands in the right hand also reports success.
    const bool held = Equipped(actor, kLeftIndex).object == object;
    if (!held) RecordRightSlot(actor, false);
    else {
        BindLeft(actor, object, before);
        RememberChoice(actor, object);
        displaced.erase(actor.GetFormID());
        // Now, not once Maintain has seen it: a weapon picked in the Pip-Boy can be displaced before the game runs again.
        lastLeft[actor.GetFormID()] = HandOf(actor, kLeftIndex);
        lastRight[actor.GetFormID()] = HandOf(actor, kRightIndex);
    }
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
    // type has no index for LeftHand. The lookup fails and the unequip stops after clearing index 1. It leaves the 3D
    // and the stack's worn flag behind (1.11.240). Naming the stack skips the lookup. With the same form in the right hand,
    // the one stack and its one worn flag serve both hands, so that case keeps the short unequip and Maintain takes the
    // 3D. The full unequip's 3D removal is queued and empties the shield biped object whatever holds it by then, so a
    // taken-over left weapon gets the short unequip too: its worn flag is cleared first and its 3D now.
    // A shield's own equip type finds its stack, so it always takes the full unequip.
    const bool weapon = Weapon(left->item.object);
    const Hand hand = WornLeft(actor, { left->item.object, left->item.instanceData }), right = HandOf(actor, kRightIndex);
    const bool sameForm = right.form == hand.form;
    if (!takenOver) RememberChoice(actor, hand.form);
    const auto stackID = weapon && (sameForm || takenOver) ? kAnyStack : EquippedStack(actor, hand);
    // Two copies of one form are two stacks, each with its own worn flag.
    if (weapon && (takenOver || sameForm)) ClearWornFlag(actor, hand, hand == right);
    ownUnequip = true;
    RE::ActorEquipManager::GetSingleton()->UnequipObject(&actor, &left->item, 1, leftSlot, stackID, false, true, false, true, nullptr);
    ownUnequip = false;
    handstacks::Remember(actor.GetFormID(), nullptr, {});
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

bool Redirected(RE::Actor* actor, const RE::TESForm* object, bool namesLeftSlot)
{
    if (ownUnequip || !actor || !object || !Weapon(object) || !actor->currentProcess) return false;
    const bool leftHolds = Equipped(*actor, kLeftIndex).object == object;
    if (!RedirectsUnequip(leftHolds, Equipped(*actor, kRightIndex).object == object, namesLeftSlot)) return false;
    spdlog::info("left hand: {:08X} engine unequip of {:08X}; through the left hand", actor->GetFormID(), object->GetFormID());
    Unequip(*actor);
    return true;
}

// The engine took the left weapon out itself (the right hand got an item whose slot conflicts, or a shield took
// index 1): that unequip leaves the stack's worn flag behind, which makes the old left weapon the right hand's item,
// or a worn item in no hand.
void PutRightDisplaced(RE::Actor& actor)
{
    const auto id = actor.GetFormID();
    const auto last = lastLeft.find(id);
    const auto left = HandOf(actor, kLeftIndex), right = HandOf(actor, kRightIndex);
    if (last == lastLeft.end() || last->second.form == left.form) return;
    const auto was = lastRight[id];
    if (last->second == right && was.form && was != right) {
        EquipDefault(actor, was);
        spdlog::info("left hand: {:08X} displaced left weapon took the right hand; {:08X} equipped there again", id, was.form->GetFormID());
    } else {
        const auto worn = WornLeft(actor, last->second);
        if (UnwearTarget(actor, worn, worn == right) && EquippedStack(actor, worn) != kAnyStack) {
            ClearWornFlag(actor, worn, worn == right);
            spdlog::info("left hand: {:08X} left weapon {:08X} displaced; worn flag cleared", id, worn.form->GetFormID());
        }
    }
    if (!left.form) displaced.insert(id);
    if (!Weapon(left.form)) handstacks::Remember(id, nullptr, {});
    lastLeft.erase(id);
}

// The Pip-Boy's equip toggle on the left weapon comes here (index 1 named): the engine's full unequip removes the right
// weapon's geometry with it.
void UnequipItem(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::EquippedItem* item, bool queue)
{
    if (item && item->equipIndex.index == kLeftIndex && actor && !ownUnequip && Weapon(item->item.object) &&
        Equipped(*actor, kLeftIndex).object == item->item.object) {
        Unequip(*actor);
        return;
    }
    originalUnequipItem(manager, actor, item, queue);
}

bool UnequipObject(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::BGSObjectInstance* object, std::uint32_t number,
    const RE::BGSEquipSlot* slot, std::uint32_t stackID, bool queue, bool force, bool sounds, bool now, const RE::BGSEquipSlot* replaced)
{
    if (object && Redirected(actor, object->object, slot == leftSlot)) return true;
    const bool done = originalUnequip(manager, actor, object, number, slot, stackID, queue, force, sounds, now, replaced);
    // At once for the player: Maintain does not run in the Pip-Boy, whose list kept showing the weapon as worn. Not
    // while the right hand holds the same copy: PutRightDisplaced may equip then, and this can be inside an equip.
    if (!ownUnequip && slot == leftSlot && actor && IsPlayer(*actor))
        if (const auto last = lastLeft.find(actor->GetFormID()); last != lastLeft.end() && last->second != HandOf(*actor, kRightIndex))
            PutRightDisplaced(*actor);
    return done;
}

using DetachModParentsFn = void (*)(RE::NiPointer<RE::NiAVObject>*, RE::NiNode*);
DetachModParentsFn originalDetachModParents{};

// BipedAnim::RemovePart takes a removed part's mod attach points (P-Barrel...) off the first node of that name in the
// actor's whole skeleton. With a weapon in each hand that can be the other weapon's (barrel and ProjectileNode of the
// other hand's gun), so a weapon's search stays in its own clone, where its mod nodes sit. `part` is &BIPOBJECT::partClone.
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
    if (drawAfterLoad && IsPlayer(actor)) {
        if (!loadSettling) loadSettling = now;
        else if (now - *loadSettling >= 2 * kSettle) {
            drawAfterLoad = false;
            loadSettling.reset();
            if (const auto* item = offhand.load()) {
                const bool twins = Weapon(item) && Equipped(actor, kRightIndex).object == item;
                if (twins) LogReload(actor, item, "before");
                const auto* held = Equipped(actor, kLeftIndex).object;
                if (LeftHolds(actor, item, {}) || (twins && !held && WornCopies(actor, item).keys.size() == 1))
                    RecoverChoice(actor, item);
                else if (!twins || !held) Draw(actor, item);
                if (twins) verifyLoad = now + 3 * kSettle;
            }
        }
    }
    const auto leftHand = HandOf(actor, kLeftIndex), rightHand = HandOf(actor, kRightIndex);
    const auto *left = leftHand.form, *right = rightHand.form;
    const bool has3D = Has3D(actor);
    if (verifyLoad && now >= *verifyLoad && IsPlayer(actor)) {
        verifyLoad.reset();
        if (const auto* item = offhand.load()) {
            LogReload(actor, item, "settled");
            // Allow one rebuild for a stale biped entry even if the two inventory flags are already valid.
            if (!retriedModel && left == item && right == item && has3D && !Attached(actor, item, true) && !Attached(actor, item, false) &&
                handstacks::Lookup(id, item).Twin(WornCopies(actor, item).keys, 1) && reattached.insert(id).second) {
                retriedModel = true;
                spdlog::warn("left hand: reload {:08X} missing both model attachments, rebuilding once", item->GetFormID());
                RememberChoice(actor, item);
                Unequip(actor, true);
                auto* weapon = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(item));
                if (const auto stack = FreeStack(actor, weapon)) Equip(actor, weapon, *stack);
                verifyLoad = now + 3 * kSettle;
                return;
            }
        }
    }
    if (auto& seen = seenHands[id]; seen != std::pair{ left, right }) {
        seen = { left, right };
        spdlog::info("left hand: {:08X} hands now: {}{}", id, Hands(actor), has3D ? "left 3D" : "no left 3D");
    }

    PutRightDisplaced(actor);
    // Remembered while the left weapon's 3D is in place: the hands as their owner set them.
    if (Weapon(left) && has3D) {
        lastLeft[id] = leftHand;
        lastRight[id] = rightHand;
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
    const bool unresolved = !has3D && left && left == right && IsPlayer(actor) && !handstacks::Lookup(id, left).left.stack;
    if (Weapon(left) && !has3D && !unresolved && !(drawAfterLoad && IsPlayer(actor))) {
        if (const auto [since, fresh] = lost.try_emplace(id, now); !fresh && now - since->second > kSettle && reattached.insert(id).second) {
            spdlog::info("left hand: {:08X} left weapon {:08X} lost its 3D; equipping it again", id, left->GetFormID());
            // With different weapons in the hands the rebuild also makes the left one the right hand's item (its worn
            // flag names index 0): the right hand gets its weapon back first.
            if (const auto was = lastRight[id]; rightHand == leftHand && was.form && was != rightHand) EquipDefault(actor, was);
            auto* object = static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(left));
            RememberChoice(actor, object);
            Unequip(actor, true);
            const auto stack = IsPlayer(actor) && offhand.load() == object ? FreeStack(actor, object) : FreeStackOf(actor, leftHand);
            if (stack) Equip(actor, object, *stack);
        }
    } else {
        lost.erase(id);
        reattached.erase(id);
    }

    SyncCull(actor);
}

void Reset()
{
    CancelLoad();
    handstacks::Reset();
    stale.clear();
    lost.clear();
    reattached.clear();
    displaced.clear();
    lastLeft.clear();
    lastRight.clear();
    seenHands.clear();
    // The load rebuilds every copy. Retain only persistent evidence.
    std::scoped_lock guard(copyLock);
    offhandCopy.instance = {};
    offhandCopy.row.clear();
    offhandCopy.copies.clear();
    offhandCopy.identity.key.stack = offhandCopy.identity.key.extra = 0;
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
detail::Ordered<AttackHandler> attackHandlers;

bool AttackConsumed(void*, const RE::ButtonEvent* event)
{
    bool handled{};
    attackHandlers.ForEach([&](AttackHandler attack) { handled = handled || attack(event); });
    return handled;
}
}  // namespace

bool AddAttackHandler(int order, AttackHandler handler)
{
    if (!handler) return false;
    static const bool installed = [] {
        static REL::Trampoline trampoline{ "FusionFramework_LeftAttack" };
        const auto code = PassThroughStub(reinterpret_cast<std::uintptr_t>(&AttackConsumed));
        trampoline.create(code.size());
        auto* stub = static_cast<std::uint8_t*>(trampoline.allocate(code.size()));
        std::memcpy(stub, code.data(), code.size());
        return hooks::Install({ ids::LeftHand::HandleLeftAttack, stub, reinterpret_cast<void**>(stub + kOriginalSlot) }, "left attack");
    }();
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
    std::uint32_t none{};
    defaultKey.compare_exchange_strong(none, virtualKey);
    ListenForKeys();
}

void SetPadButton(PadButton button)
{
    padButton = button;
}

void SetNotices(bool on)
{
    notices = on;
}

PadButton ChosenPadButton()
{
    RegisterHotkeys();
    const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, "OffhandPad");
    const int first = fusionui::keys::HeldPadButton(modifiers);
    // The Pip-Boy's hints know View chords only.
    if (first && first != kViewKey) return {};
    return { fusionui::keys::GamepadButtonCode(key), first != 0 };
}

// After every mod at kGameDataReady named its key and button, so they are the defaults; the player's choice wins.
void RegisterHotkeys()
{
    static std::once_flag once;
    std::call_once(once, [] {
        const auto pad = padButton.load();
        const int padKey = fusionui::keys::FromGamepadMask(pad.button);
        const int padModifiers = pad.view ? fusionui::keys::PadHeld(kViewKey) : 0;
        const auto describe = [](fusionui::keys::Binding& binding) {
            binding.contexts = { "Pip-Boy" };
            binding.conditions = translations::Text("Makes the selected Pip-Boy item your offhand. On LB, View stands in where the page uses LB.");
        };
        fusionui::keys::RegisterHandledHotkey(kProvider, "Fusion Framework", { "OffhandKey", "Set Offhand", static_cast<int>(defaultKey.load()) }, describe);
        fusionui::keys::RegisterHandledHotkey(kProvider, "Fusion Framework", { "OffhandPad", "Set Offhand (controller)", padKey, padModifiers }, describe);
    });
}

void Toggle()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Available()) return;
    CancelLoad();
    // The equipped item, not the biped: the left weapon's 3D outlives the unequip for a moment.
    if (const auto* held = Equipped(*player, kLeftIndex).object) {
        // A hand spell sits at index 1 too: the rule that takes the held item empties the hand its own way.
        for (const auto& rule : offhandRules)
            if (rule.toggle && rule.takes(*player, held)) return rule.toggle(*player, held);
        Unequip(*player);
        Report(translations::Text("Left hand emptied"));
        return;
    }
    const auto* item = offhand.load();
    if (!item && !offhandRules.empty()) return Report(translations::Format("No offhand: select one in the Pip-Boy ({})", KeyCap()));
    Draw(*player, item);
}

void AddOffhandRule(const OffhandRule& rule)
{
    if (!rule.takes) return;
    offhandRules.push_back(rule);
    if (offhandRules.size() == 1) RegisterOffhandHud();
    ListenForKeys();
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
    Designate(item, kAnyStack);
}

bool HeldInLeft(const RE::TESForm* item, std::uint32_t stackID)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return player && LeftHolds(*player, item, CopyAt(*player, item, stackID));
}

bool PressWouldClear(const RE::TESForm* item, std::uint32_t stackID)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return false;
    const auto copy = CopyAt(*player, item, stackID);
    return PressClears(IsOffhand(item, copy), LeftHolds(*player, item, copy));
}

void Designate(const RE::TESForm* item, std::uint32_t stackID)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !Takes(item)) return;
    CancelLoad();
    auto copy = CopyAt(*player, item, stackID);
    const bool held = LeftHolds(*player, item, copy);
    if (PressClears(IsOffhand(item, copy), held)) {
        offhand = nullptr;
        // Only its own rule takes a spell out of the hand.
        const auto rule = std::ranges::find_if(offhandRules, [&](const OffhandRule& one) { return one.toggle && one.takes(*player, item); });
        if (item->Is(RE::ENUM_FORM_ID::kSPEL) && rule != offhandRules.end()) rule->toggle(*player, item);
        else Unequip(*player);
        return Report(translations::Format("Offhand cleared: {}", Name(*item)));
    }
    {
        std::scoped_lock guard(copyLock);
        offhandCopy = std::move(copy);
    }
    offhand = item;
    Report(translations::Format("Offhand: {}", Name(*item)));
    if (!held) Draw(*player, item);
}

std::string KeyCap()
{
    const auto [key, modifiers] = fusionui::keys::CurrentHotkey(kProvider, "OffhandKey");
    fusionui::keys::Binding binding{};
    binding.key = fusionui::keys::FromKeyCode(key);
    binding.modifiers = modifiers;
    return key > 0 && key < 266 ? fusionui::keys::ChordName(binding) : translations::Text("the left-hand key");
}

std::uint32_t Key()
{
    const int key = fusionui::keys::CurrentHotkey(kProvider, "OffhandKey").first;
    return key > 0 && key < 256 ? static_cast<std::uint32_t>(key) : 0;
}

namespace {
struct TakeWorn final : RE::BGSInventoryItem::StackDataWriteFunctor {
    TakeWorn() { shouldSplitStacks = false; }
    void WriteDataImpl(RE::TESBoundObject&, RE::BGSInventoryItem::Stack& found) override
    {
        stack.reset(&found);
        flags = found.flags.underlying() & std::to_underlying(RE::BGSInventoryItem::Stack::Flag::kSlotMask);
        found.flags.reset(RE::BGSInventoryItem::Stack::Flag::kSlotMask);
    }
    RE::BSTSmartPointer<RE::BGSInventoryItem::Stack> stack;
    std::uint16_t flags{};
};

struct IsStack final : RE::BGSInventoryItem::StackDataCompareFunctor {
    explicit IsStack(const RE::BGSInventoryItem::Stack* stack) : stack_(stack) {}
    bool CompareData(const RE::BGSInventoryItem::Stack& stack) override { return &stack == stack_; }
    const RE::BGSInventoryItem::Stack* stack_;
};

struct GiveWorn final : RE::BGSInventoryItem::StackDataWriteFunctor {
    explicit GiveWorn(std::uint16_t flags) : flags_(flags) { shouldSplitStacks = false; }
    void WriteDataImpl(RE::TESBoundObject&, RE::BGSInventoryItem::Stack& stack) override
    {
        stack.flags.set(static_cast<RE::BGSInventoryItem::Stack::Flag>(flags_));
    }
    std::uint16_t flags_;
};
}  // namespace

void BeforeSave()
{
    unworn.clear();
    if (auto* player = RE::PlayerCharacter::GetSingleton()) {
        const auto left = HandOf(*player, kLeftIndex);
        if (Weapon(left.form)) {
            WornLeft(*player, left);
            RememberChoice(*player, left.form);
            lastLeft[player->GetFormID()] = left;
        }
    }
    for (const auto& [id, hand] : lastLeft) {
        auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
        // A copy both hands share (one stack of two) keeps its flag: the right hand needs it.
        if (!actor || HandOf(*actor, kLeftIndex) != hand) continue;
        const auto wornHand = WornLeft(*actor, hand);
        auto target = UnwearTarget(*actor, wornHand, HandOf(*actor, kRightIndex) == wornHand);
        if (!target) continue;
        FindWornCopy worn{ wornHand.instance.get(), *target };
        TakeWorn take;
        actor->FindAndWriteStackDataForInventoryItem(static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(hand.form)), worn, take);
        if (take.stack) unworn.push_back({ actor, hand.form, take.stack, take.flags });
    }
}

void AfterSave()
{
    for (const auto& one : unworn) {
        IsStack same{ one.stack.get() };
        GiveWorn give{ one.flags };
        one.actor->FindAndWriteStackDataForInventoryItem(static_cast<RE::TESBoundObject*>(const_cast<RE::TESForm*>(one.form)), same, give);
    }
    unworn.clear();
}

void Save(const F4SE::SerializationInterface* serial)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* item = offhand.load();
    if (!player || !item) return;
    OffhandCopy copy;
    {
        std::scoped_lock guard(copyLock);
        copy = offhandCopy;
    }
    std::vector<std::uint32_t> words{ item->GetFormID(), LeftHolds(*player, item, {}), copy.known };
    for (const auto mod : copy.mods) words.push_back(static_cast<std::uint32_t>(mod >> 24)), words.push_back(static_cast<std::uint32_t>(mod & 0xFFFFFF));
    if (!serial->OpenRecord(kSaveTag, kSaveVersion) || !serial->WriteRecordData(words.data(), static_cast<std::uint32_t>(words.size() * sizeof(std::uint32_t)))) {
        spdlog::error("left hand: offhand save failed");
        return;
    }
    // Leave LHND v1 intact for older DLLs. Only persistent facts go into the optional companion record.
    if (Weapon(item) && copy.identity.health) {
        const auto& key = copy.identity.key;
        const std::uint32_t record[]{item->GetFormID(), key.base, key.uid, std::bit_cast<std::uint32_t>(*copy.identity.health)};
        if (!serial->OpenRecord(kIdentityTag, 1) || !serial->WriteRecordData(record, sizeof(record)))
            spdlog::error("left hand: offhand identity save failed");
    }
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type == kIdentityTag) {
        std::uint32_t record[4]{};
        if (version != 1 || length != sizeof(record) || serial->ReadRecordData(record, length) != length) return true;
        const auto id = serial->ResolveFormID(record[0]);
        const auto* item = offhand.load();
        handstacks::Saved saved;
        if (!item || !id || item->GetFormID() != *id || !handstacks::ReadSaved({record + 1, 3}, saved)) return true;
        if (saved.key.base) {
            const auto base = serial->ResolveFormID(saved.key.base);
            if (!base) return true;
            saved.key.base = *base;
        }
        std::scoped_lock guard(copyLock);
        offhandCopy.identity = saved;
        return true;
    }
    if (type != kSaveTag) return false;
    std::vector<std::uint32_t> words(length / sizeof(std::uint32_t));
    if (version != kSaveVersion || words.size() < 3 || words.size() % 2 == 0 || length % sizeof(std::uint32_t) ||
        serial->ReadRecordData(words.data(), length) != length)
        return true;
    const auto id = serial->ResolveFormID(words[0]);
    const auto* item = id ? RE::TESForm::GetFormByID(*id) : nullptr;
    if (!item) return true;
    OffhandCopy copy{ .known = words[2] != 0 };
    for (std::size_t i = 3; i + 1 < words.size(); i += 2)
        if (const auto mod = serial->ResolveFormID(words[i])) copy.mods.push_back(std::uint64_t{ *mod } << 24 | words[i + 1]);
    std::ranges::sort(copy.mods);
    {
        std::scoped_lock guard(copyLock);
        offhandCopy = std::move(copy);
    }
    offhand = item;
    drawAfterLoad = words[1] != 0;
    return true;
}

void Revert()
{
    handstacks::Reset();
    offhand = nullptr;
    CancelLoad();
    std::scoped_lock guard(copyLock);
    offhandCopy = {};
}
}  // namespace fusionframework::lefthand
