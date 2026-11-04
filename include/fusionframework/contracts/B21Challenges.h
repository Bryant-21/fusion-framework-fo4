#pragma once
// The challenges B21_Challenges offers other B21 mods through fusionframework::api (Api.h): completion and active
// state by challenge id (the object id of the challenge's catalog FormKey), and the hooks a mod registers to pay
// its own rewards. B21_Challenges publishes it at plugin load; callers find it at kGameDataReady or later and do
// without it when it is missing. Append fields only, and read them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

// What one mod adds to challenge rewards. Any callback may be null; null means that reward is skipped.
// Registering again replaces the earlier hooks.
struct B21Challenges_Hooks
{
    std::uint32_t size;
    // Catalog perk card packs count as rewards (decided once, at kGameDataReady).
    bool (*perkCardPacksEnabled)();
    // The perk card system can take packs now (a save is loaded and valid).
    bool (*perkCardPacksAvailable)();
    // Main thread. True when the packs were accepted; false keeps them pending for a later try.
    bool (*grantPerkCardPacks)(std::uint64_t count);
};

// B21Challenges_State values.
enum B21Challenges_State : std::int32_t {
    B21Challenges_Unknown = -1,  // busy, unloaded, or challenges are off
    B21Challenges_No = 0,
    B21Challenges_Yes = 1,
};

struct B21Challenges_Api
{
    std::uint32_t size;
    // Challenges are on, the catalog loaded and a valid save is running.
    bool (*available)();
    // Any thread (a leveled roll on a loader thread): never waits on the challenge state.
    std::int32_t (*isCompleted)(std::uint32_t id);
    // In the current daily/weekly roll, not completed, prerequisites met; No for an id nobody offers.
    std::int32_t (*isActive)(std::uint32_t id);
    void (*registerHooks)(const B21Challenges_Hooks* hooks);
};

inline constexpr const char* kB21ChallengesApi = "B21_Challenges";
