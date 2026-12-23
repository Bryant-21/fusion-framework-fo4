#pragma once
// The companion team B21_Teams offers other B21 mods through fusionframework::api (Api.h): who is on the player's
// team, and the hooks a mod registers to add its own members and data. B21_Teams publishes it at plugin load;
// callers find it at kGameDataReady or later and do without it when it is missing. Append fields only, and read
// them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

namespace RE {
class Actor;
class TESObjectREFR;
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
    std::int32_t slot;   // light slot 0..15, -1 for other roles
};

// Extra text and level a mod shows on a member's team HUD row.
struct B21Teams_HudRow
{
    char subtitle[128];  // UTF-8; empty for none
    std::int32_t level;  // <= 0 hides it
    bool levelUp;
};

enum B21Teams_Order : std::int32_t {
    B21Teams_Follow = 0,
    B21Teams_Wait = 1,
    B21Teams_Come = 2,
    B21Teams_Attack = 3,
    B21Teams_Stop = 4,
    B21Teams_CombatClothes = 5,
    B21Teams_TownClothes = 6,
    B21Teams_EnterArmor = 7,
    B21Teams_ExitArmor = 8,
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
    // Main thread, owned members only. Ignore unsupported B21Teams_Order values. Target is optional.
    void (*order)(RE::Actor* actor, std::int32_t kind, RE::TESObjectREFR* target);
};

// A team HUD row for something that follows the player but is not an actor (a mech on its own). B21_Teams copies it.
struct B21Teams_Guest
{
    std::uint32_t size;
    std::uint32_t id;        // the caller's reference form ID
    const char* name;        // UTF-8
    float health;            // 0-1; below 0 hides the bar
    const std::uint8_t* rgba;  // 128 x 128 straight-alpha RGBA, styled as an icon portrait; null keeps the last one
};

enum B21Teams_Place : std::int32_t {
    B21Teams_Following = 0,
    B21Teams_Waiting = 1,  // told to wait
    B21Teams_Home = 2,     // sent home; no longer on the team
};

// A member a map shows: everyone on the team, and those sent home.
struct B21Teams_MapMember
{
    std::uint32_t formID;
    std::int32_t role;   // B21Teams_Role; sent-home members are B21Teams_Light
    std::int32_t place;  // B21Teams_Place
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
    // Any thread: adds or updates the guest row of `guest->id` after the members' rows, until removeGuest.
    void (*setGuest)(const B21Teams_Guest* guest);
    void (*removeGuest)(std::uint32_t id);
    // Any thread: members() plus those sent home, each with where it is. Copies as members() does.
    std::uint32_t (*mapMembers)(B21Teams_MapMember* out, std::uint32_t capacity);
    // Any thread: the member's team HUD portrait, already cut to the player's portrait shape, as 128 x 128
    // straight-alpha RGBA into `rgba` (may be null). Returns its revision, which changes with the picture; 0: none.
    std::uint64_t (*portrait)(std::uint32_t formID, std::uint8_t* rgba);
};

inline constexpr const char* kB21TeamsApi = "B21_Teams";
