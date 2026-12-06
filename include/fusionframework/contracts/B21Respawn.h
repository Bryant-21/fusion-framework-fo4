#pragma once
// Death, respawn and revive, which B21_Respawn offers other B21 mods through fusionframework::api (Api.h). B21_Respawn
// owns the player death hook and publishes this table at plugin load; another mod registers hooks for its own
// deaths, revivers and activities at kGameDataReady or later. Every hook may be null and is then skipped (plain
// behaviour). Append fields only, and read them through FUSIONFRAMEWORK_API_HAS.
#include <cstdint>

namespace RE {
class Actor;
class PlayerCharacter;
class TESBoundObject;
}

enum B21Respawn_DeathHandling : std::int32_t {
    B21Respawn_DeathNone = 0,        // B21_Respawn's own flow
    B21Respawn_DeathAbsorb = 1,      // the mod recovered the player just now: heal and return
    B21Respawn_DeathScreen = 2,      // show the death screen without a bag or map, then call recoverAfterDeath
};

// One reputation row on the respawn map. name and tier are translation keys or text (UTF-8).
struct B21Respawn_Standing
{
    char code[32];
    char name[64];
    char tier[64];
    float value, progress, remaining;
    bool maximum;
    std::int32_t tierIndex;
};

// Called on the game thread inside B21_Respawn's death flow, in this order on a lethal hit: interceptDeath, then
// the reviver hooks, then classifyDeath.
struct B21Respawn_Hooks
{
    std::uint32_t size;
    // True when the mod kept the player alive (a death-preventing perk). Nothing else happens then.
    bool (*interceptDeath)(RE::PlayerCharacter* player);
    // A B21Respawn_DeathHandling for this death.
    std::int32_t (*classifyDeath)(RE::PlayerCharacter* player);
    // RESPAWN on a B21Respawn_DeathScreen death, and after loading a save made on one. True once attempted; false
    // while the mod cannot recover yet (B21_Respawn retries for a few seconds of play).
    bool (*recoverAfterDeath)();
    // The mod's own reviver (a perk that sends a stranger). True when it should come for this lethal hit.
    bool (*reviverRolls)(RE::PlayerCharacter* player);
    // Places that reviver beside the player; null when it cannot.
    RE::Actor* (*reviverSpawn)(RE::PlayerCharacter* player);
    // Removes the placed reviver, if any (after its revive, a failed one, or a load).
    void (*reviverDismiss)();
    // The player takes part in an activity: the "Activities only" respawn mode respawns only then.
    bool (*inActivity)(RE::PlayerCharacter* player);
    // The player is inside a timed operation whose repeated deaths lengthen the respawn countdown.
    bool (*inTimedOperation)(RE::PlayerCharacter* player);
    // That operation is still running anywhere (its death count resets once it is not).
    bool (*timedOperationRunning)();
    // A map position the player must not respawn at (a lethal zone).
    bool (*unsafeRespawn)(std::uint32_t worldFormID, float x, float y);
    // An item the death bag never takes.
    bool (*keepOnDeath)(const RE::TESBoundObject* object);
    // Copies up to `capacity` rows into `out` (may be null) and returns how many there are.
    std::uint32_t (*reputation)(B21Respawn_Standing* out, std::uint32_t capacity);
};

struct B21Respawn_Api
{
    std::uint32_t size;
    // The player death hook is installed (a mod's death-preventing perk can rely on interceptDeath).
    bool (*deathHookReady)();
    // Registering again replaces the earlier hooks.
    void (*registerHooks)(const B21Respawn_Hooks* hooks);
};

inline constexpr const char* kB21RespawnApi = "B21_Respawn";
