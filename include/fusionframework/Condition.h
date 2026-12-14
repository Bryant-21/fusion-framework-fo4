#pragma once
// Equipment condition engine, shared by every condition mod. FusionFramework.dll owns the engine side: the item
// stack a condition belongs to and its ExtraHealth writes, broken items refused at Actor::EquipObject and unequipped
// with the break sound, which shot, swing and hit used which weapon and armor, the starting condition of NPC weapons
// (once per actor inventory, kept in the framework's co-save), the engine's power armor wear, and the health the
// damage and armor rating formulas see. A condition mod registers Rules: how much condition each use costs and what
// an NPC's weapon starts at. B21_CND is one such mod (docs/condition.md).
//
// Nothing is hooked until a mod registers something. Register at kGameDataReady, main thread.
#include "fusionframework/ConditionRules.h"

#include <RE/Fallout.h>

#include <cstdint>
#include <optional>
#include <vector>

namespace fusionframework::condition {

// One inventory stack of a weapon or armor, as it was when captured. A selection goes stale when the stack splits,
// merges or changes, or a save loads: refresh it before writing.
struct EquipmentSelection {
    RE::ObjectRefHandle owner;
    RE::TESBoundObject* object{};
    RE::BSTSmartPointer<RE::BGSInventoryItem::Stack> stack;
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
    std::vector<std::uint32_t> attachments;  // enabled OMOD form ids
    std::uint32_t count{};
    std::uint64_t generation{};
    float health{1.0F};
};

struct WriteResult {
    bool applied{};
    // The stack that holds the written condition, when the engine's split or merge left it findable.
    std::optional<EquipmentSelection> selected;
    explicit operator bool() const { return applied; }
};

// Any thread (they take the owner's inventory lock).
std::optional<EquipmentSelection> SelectEquipment(RE::TESObjectREFR& owner, RE::TESBoundObject* object, std::uint32_t stackID);
std::optional<EquipmentSelection> RefreshSelection(const EquipmentSelection& selected);
bool SelectionIsCurrent(const EquipmentSelection& selected);
// The worn stack behind an equipped weapon. `equipIndex` (0 right hand, 1 left) tells two like weapons apart.
std::optional<EquipmentSelection> SelectEquippedWeapon(RE::Actor& actor, const RE::BGSObjectInstance& equipped,
    std::uint32_t equipIndex = 0);
// Writes `health` (0..2) to the selected stack. Game thread.
WriteResult WriteCondition(const EquipmentSelection& selected, float health);
// Applies to the entire selected stack without splitting it. Same validation and receipt as WriteCondition.
WriteResult WriteStackCondition(const EquipmentSelection& selected, float health);
// Unequips the stack when it is broken (health 0), with the break sound for the player. Game thread.
bool UnequipBroken(const EquipmentSelection& selected);
bool UnequipBroken(const WriteResult& written);
// Bumped on every condition write and equip; a cache keyed on it knows when to read again.
std::uint64_t Revision();
void NotifyChanged();

// A condition mod's rules. Every function is optional; the player's gear only, except startingCondition.
struct Rules {
    // Condition (1 = full) the weapon loses for one shot or swing; `bash` for a bash or a melee weapon's hit.
    // Negative repairs, up to full. Game thread.
    float (*weaponLoss)(const EquipmentSelection& weapon, bool bash){};
    // Condition the worn armor loses when `incoming` (may be empty) hits the limb it protects. Game thread.
    float (*armorLoss)(const EquipmentSelection& armor, const RE::BGSObjectInstanceT<RE::TESObjectWEAP>& incoming){};
    // How the engine's own power armor wear on the piece is scaled. Called before the engine locks the inventory, so
    // it may read other stacks and roll dice. Null keeps the engine's wear unchanged.
    PowerArmorLoss (*powerArmorLoss)(const EquipmentSelection& piece){};
    // Starting condition (0..2) of an NPC's weapon stack that has none yet. nullopt means try again when the actor next
    // loads.
    std::optional<float> (*startingCondition)(RE::Actor& actor, const EquipmentSelection& weapon){};
    // The health the engine's weapon damage and armor rating formulas see for an item at `health`. Null uses the item's
    // own, which is vanilla scaling.
    float (*combatHealth)(float health){};
};

// One rules table at a time; a later call replaces it, null removes it. Installs the equip, combat, power armor and
// event hooks; false (and nothing changes) when one is unavailable on this runtime. `rules` must outlive the process.
bool SetRules(const Rules* rules);
// Rules are registered and their hooks installed.
bool Ready();
// The shot, swing and hit events (and so the Listeners) are running.
bool EventsReady();

// Refuses an equip; registered blockers run before the broken-item check. Any mod (item levels).
using EquipBlocker = bool (*)(RE::Actor& actor, const RE::BGSObjectInstance& object);
bool AddEquipBlocker(EquipBlocker blocker);
// Added to an armor's rating bonus.
using ArmorRatingModifier = float (*)(const RE::TESObjectARMO* armor, const RE::TBO_InstanceData* instance);
bool AddArmorRatingModifier(ArmorRatingModifier modifier);

using Projectiles = RE::BSTArray<RE::NiPointer<RE::Projectile>, RE::BSScrapArrayAllocator>;
// The player's attacks as the engine tracks them, for features that react to the same attacks. Any field may be null.
struct Listeners {
    // The player fired; `token` names this attack until its hits land (the same token in directHit).
    void (*weaponFired)(std::uint64_t token, const Projectiles& projectiles){};
    // A non-explosion hit of the player's attack `token` landed.
    void (*directHit)(std::uint64_t token){};
    // Actor::ResetInventory just re-rolled the actor's inventory.
    void (*actorReset)(RE::Actor* actor){};
};
// Listeners add up and run in registration order. Installs the events.
bool AddListeners(const Listeners& listeners);

}  // namespace fusionframework::condition
