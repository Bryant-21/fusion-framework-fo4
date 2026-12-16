#pragma once
// The companion team B21_Teams offers other B21 mods through fusionframework::api (Api.h): who is on the player's
// team, and the hooks a mod registers to add its own members and data. B21_Teams publishes it at plugin load;
// callers find it at kGameDataReady or later and do without it when it is missing. Append fields only, and read
// them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

namespace RE {
class Actor;
}

enum B21Teams_Role : std::int32_t {
    B21Teams_Lead = 0,      // vanilla Followers.Companion
    B21Teams_Dogmeat = 1,   // vanilla Followers.DogmeatCompanion
    B21Teams_Light = 2,     // a light slot of the team quest
    B21Teams_Parallel = 3,  // a player teammate with its own follower system
};

struct B21Teams_Member
{
    std::uint32_t formID;
    std::uint32_t tags;  // what the registered tags() returned for this actor at the last refresh
    std::int32_t role;   // B21Teams_Role
    std::int32_t slot;   // light slot 0..7, -1 for other roles
};

// Extra text and level a mod shows on a member's team HUD row.
struct B21Teams_HudRow
{
    char subtitle[128];  // UTF-8; empty for none
    std::int32_t level;  // <= 0 hides it
    bool levelUp;
};

// What one mod adds to the team. Any callback may be null. Registering again replaces the earlier hooks.
struct B21Teams_Hooks
{
    std::uint32_t size;
    // Main thread, at each roster refresh (four times a second): bits the caller defines, read back in tags.
    std::uint32_t (*tags)(RE::Actor* actor);
    // Members this mod manages itself: they can't lead, get no TEAM menu, and leave through release().
    bool (*owns)(RE::Actor* actor);
    // Main thread: the member must leave the team (dead, slots lowered, multiple companions off).
    void (*release)(RE::Actor* actor);
    // F4SE task thread, twice a second: fills the member's HUD row extras.
    void (*hudRow)(std::uint32_t formID, B21Teams_HudRow* out);
};

struct B21Teams_Api
{
    std::uint32_t size;
    // Multiple companions are on and the team's records and script are intact.
    bool (*enabled)();
    // Any thread. The roster is refreshed four times a second.
    bool (*isMember)(std::uint32_t formID);
    bool (*hasMembers)();
    // Copies up to `capacity` members into `out` (may be null) and returns how many there are.
    std::uint32_t (*members)(B21Teams_Member* out, std::uint32_t capacity);
    // Call right before moving the player (respawn, raids): following members catch up on arrival.
    void (*expectArrival)();
    // For a move that failed to start.
    void (*cancelArrival)();
    void (*registerHooks)(const B21Teams_Hooks* hooks);
    // Any thread: ranks of this perk form a member lends the player now (0 or 1). A mode that refunds removed perks
    // (a skill reset) refunds none for these; B21_Teams lends them again.
    std::uint8_t (*lentRanks)(std::uint32_t perkFormID);
};

inline constexpr const char* kB21TeamsApi = "B21_Teams";
