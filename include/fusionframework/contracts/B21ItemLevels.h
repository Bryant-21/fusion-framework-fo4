#pragma once
// Item levels (B21_ItemLevels) for other B21 mods, through fusionframework::api (Api.h). B21_ItemLevels publishes the
// table at plugin load; callers find it at kGameDataReady or later and do without it when it is missing (no item
// has a level then). Every table here is append-only: read fields added later through FUSIONFRAMEWORK_API_HAS.
// Registered tables must outlive the process (statics).
#include <cstdint>

#include <RE/Fallout.h>

// Per-item level curves from another mod's data (Tales: its converted gear's own curves). Gear the provider
// doesn't know follows B21_ItemLevels' generic curves. Any thread. Each returns false when the item has no curves
// of its own.
struct B21ItemLevels_Curves
{
    std::uint32_t size;
    // Physical damage at `level` over the weapon's baked damage (1 when it has curves but no damage curve).
    bool (*weaponFactor)(const RE::TESObjectWEAP* weapon, float level, float* factor);
    // One damage type at `level` over its baked value (1 when the weapon has no curve for that type).
    bool (*typedFactor)(const RE::TESObjectWEAP* weapon, const RE::BGSDamageType* type, float level, float* factor);
    // Armor rating at `level` minus the baked rating (0 when the armor has curves but no physical one).
    bool (*armorRatingDelta)(const RE::TESObjectARMO* armor, float level, float* delta);
    // One typed resistance at `level` minus its baked value (0 when the armor has no curve for it), each curve's change
    // kept from taking `current` (what the worn piece itself gives) below zero.
    bool (*resistanceDelta)(const RE::TESObjectARMO* armor, const RE::ActorValueInfo* resistance, float level,
                            float current, float* delta);
};

struct B21ItemLevels_Api
{
    std::uint32_t size;
    // Item levels are on ([ItemLevels] bItemLevels) and installed.
    bool (*enabled)();
    // The level of a weapon (armor = false) or armor instance; 0 when it has none.
    std::uint16_t (*levelOf)(const RE::TBO_InstanceData* instance, bool armor);
    // A later call replaces the earlier table; null removes it.
    void (*setCurves)(const B21ItemLevels_Curves* curves);
};

inline constexpr const char* kB21ItemLevelsApi = "B21_ItemLevels";
