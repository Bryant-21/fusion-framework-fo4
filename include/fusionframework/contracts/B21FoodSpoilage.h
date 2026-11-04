#pragma once
// Food spoilage B21_FoodSpoilage offers other B21 mods through fusionframework::api (Api.h). Callers find it at
// kGameDataReady or later and do without it when it is missing. Append fields only, and read them through
// FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

struct B21FoodSpoilage_Api
{
    std::uint32_t size;
    // True once food profiles are loaded and spoilage runs (the setting may still pause it).
    bool (*enabled)();
    // Sets the provider of the player's inventory spoil-rate bonus (-0.9 = 90% slower; the result is clamped to
    // 0.1-1x). Read on the main thread every few seconds; null clears it. One provider: a later call replaces it.
    void (*setPlayerRateBonus)(float (*bonus)());
};

inline constexpr const char* kB21FoodSpoilageApi = "B21_FoodSpoilage";
