#pragma once
// Equipment condition and repair (B21_CND) for other B21 mods, through fusionframework::api (Api.h). B21_CND
// publishes the table at plugin load; callers find it at kGameDataReady or later and do without it when it is
// missing (their effects then leave condition alone). Every table here is append-only: read fields added later
// through FUSIONFRAMEWORK_API_HAS. Registered tables must outlive the process (statics).
#include <cstdint>

#include <RE/Fallout.h>

using B21CND_Projectiles = RE::BSTArray<RE::NiPointer<RE::Projectile>, RE::BSScrapArrayAllocator>;

// Condition perk effects from outside the engine's perk list (Tales' perk cards). Player only, game thread.
struct B21CND_Modifiers
{
    std::uint32_t size;
    // True when the player holds `perk` through the provider (an equipped card at or above the perk's rank).
    bool (*playerHasPerk)(RE::BGSPerk* perk);
    // A random condition effect of `perk` just applied to the player's gear (the provider may show it).
    void (*perkProcced)(RE::BGSPerk* perk);
};

// Item levels: B21_CND owns Actor::EquipObject and the armor rating bonus and asks the provider.
struct B21CND_ItemLevels
{
    std::uint32_t size;
    // True when `actor` may not equip `object` at its level.
    bool (*blocksEquip)(RE::Actor& actor, const RE::BGSObjectInstance& object);
    // Added to the armor's rating bonus.
    float (*armorRatingDelta)(const RE::TESObjectARMO* armor, const RE::TBO_InstanceData* instance);
};

// Legendary stars of an item stack: legendary enemy gear rolls a better condition, legendary stock starts overrepaired.
struct B21CND_ItemStars
{
    std::uint32_t size;
    int (*itemStars)(const RE::TESBoundObject* object, const RE::ExtraDataList* extra);
};

// New vendor stock, once per weapon stack B21_CND initializes.
struct B21CND_VendorStock
{
    std::uint32_t size;
    // A legendary effect to attach to this stocked weapon, or null. `specialty`: the vendor sells special stock.
    RE::BGSMod::Attachment::Mod* (*legendaryEffect)(RE::TESBoundObject& weapon, bool specialty);
};

// B21_CND's combat bookkeeping, for features that react to the same attacks. Any field may be null.
struct B21CND_Listeners
{
    std::uint32_t size;
    // The player fired; `token` names this attack until its hits land (the same token in directHit).
    void (*weaponFired)(std::uint64_t token, const B21CND_Projectiles& projectiles);
    // A non-explosion hit of the player's attack `token` landed.
    void (*directHit)(std::uint64_t token);
    // Actor::ResetInventory just re-rolled the actor's inventory.
    void (*actorReset)(RE::Actor* actor);
};

struct B21CND_Api
{
    std::uint32_t size;
    // Condition is on ([Condition] bCondition) and its hooks are installed.
    bool (*enabled)();
    // The shot, swing and hit events (and so the B21CND_Listeners calls) are running.
    bool (*eventsReady)();
    // True when `count` condition perk entries of `perk` at entry point `point` (163 loss, 166 repair cost,
    // 176 repair condition) are all ones B21_CND evaluates.
    bool (*supportsPerkEntry)(const RE::BGSPerk* perk, std::uint32_t point, std::uint32_t count);
    // The maximum durability the catalog gives this crafted item; false without catalog data.
    bool (*craftedMaximum)(RE::TESBoundObject* object, const RE::ExtraDataList* extra, float* maximum);
    // True when any of these vendor factions sells special stock.
    bool (*specialtyVendor)(RE::TESFaction* const* factions, std::uint32_t count);
    // Counts `kit` as a basic (or improved) repair kit next to B21_CND's own.
    void (*addRepairKit)(RE::TESObjectMISC* kit, bool improved);
    // Providers: a later call replaces the earlier table; null removes it.
    void (*setModifiers)(const B21CND_Modifiers* modifiers);
    // Installs the shared equip and armor rating hooks; false when they are unavailable.
    bool (*setItemLevels)(const B21CND_ItemLevels* levels);
    void (*setItemStars)(const B21CND_ItemStars* stars);
    void (*setVendorStock)(const B21CND_VendorStock* stock);
    // Listeners add up; each table is called in registration order.
    void (*addListeners)(const B21CND_Listeners* listeners);
    // [RepairKits] bSeparateKits: B21_CND's repair kits mend weapons only, its vehicle kits vehicles. Off, the repair
    // kits mend vehicles too; the vehicle kits (B21_CND.esp 000804, improved 000805) always do.
    bool (*separateRepairKits)();
};

inline constexpr const char* kB21CNDApi = "B21_CND";
