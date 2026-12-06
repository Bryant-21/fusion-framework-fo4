#pragma once

// FusionFramework's animation bridge API (docs/animation-bridge.md). Resolve it at F4SE kPostLoad, never during
// F4SEPlugin_Load:
//   GetProcAddress(GetModuleHandleW(L"FusionFramework.dll"), "FusionFramework_GetAnimationBridgeAPI")
// The table is always returned; with no catalog loaded every actor is unbridged.
// Actors are RE::Actor*; roles use the catalog spellings (shout, cast, attack, ...).
// Versioning: `size` is the bridge's sizeof(FusionAnimationBridgeAPI). New functions are only ever appended, so a consumer
// checks FUSIONAB_HAS(api, Function) before calling anything newer than the bridge it may run with.

#ifdef __cplusplus
#include <cstddef>
#include <cstdint>
extern "C" {
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

// A clip event (tag, payload) of a bridged actor, before FO4's handlers get it. Return true to withhold it from FO4.
// Called on the thread that runs the bridge's F4SE tasks.
typedef bool (*FusionAnimationBridgeClipEvent)(void* actor, const char* tag, const char* payload, void* user);

typedef struct FusionAnimationBridgeProfile
{
    void* race;        // TESRace* the catalog entry is for (the flying race of a flier)
    void* groundRace;  // TESRace* its ground twin, or null
    float reach;
    bool flies;
    bool walks;
} FusionAnimationBridgeProfile;

// What a bridged actor's animator plays. Set `size` to sizeof(FusionAnimationBridgeLocomotion) before the call; the bridge
// fills the fields both sides know and writes back how many bytes that was. Role names are catalog spellings, static.
typedef struct FusionAnimationBridgeLocomotion
{
    uint32_t size;
    const char* baseRole;    // idle, walk, run, sprint, turn_left, ... (the looped base clip's role)
    const char* actionRole;  // the playing action's role, or null
    float speed;             // the actor's planar speed (units/s) the animator chose the gait from
    float clipSpeed;         // the base clip's root speed (units/s)
    float rate;              // the base clip's playback rate
    float yawRate;           // radians per second, positive turns right
    bool sprinting;
    bool busy;
} FusionAnimationBridgeLocomotion;

typedef struct FusionAnimationBridgeAPI
{
    // sizeof(FusionAnimationBridgeAPI) as the bridge was built; see FUSIONAB_HAS.
    uint32_t size;
    bool (*IsBridged)(void* actor);
    // The actor's catalog profile; false for an unbridged actor.
    bool (*GetProfile)(void* actor, FusionAnimationBridgeProfile* profile);
    bool (*HasRole)(void* actor, const char* role);
    // A graph event the actor has no graph for. It plays the shout/cast clip whose attack_event it is, and any other
    // event ends a playing shout/cast. Refused (false) during a takeoff. True when the bridge took it.
    bool (*PlayEvent)(void* actor, const char* event);
    // Plays the role's clip (the actor's style picks it). True when the actor has one.
    bool (*PlayRole)(void* actor, const char* role);
    // Same callback + user once only; Unsubscribe removes that pair.
    bool (*Subscribe)(FusionAnimationBridgeClipEvent callback, void* user);
    void (*Unsubscribe)(FusionAnimationBridgeClipEvent callback, void* user);
    // Hand casting: hand 0 left, 1 right, 2 voice. FUSIONAB_HAND_START plays a cast clip whose first CastFire key is that hand
    // (voice: a shout clip); FUSIONAB_HAND_STOP ends a playing cast/shout. The release arrives through Subscribe as the clip's
    // MLh_SpellFire_Event / MRh_SpellFire_Event / Voice_SpellFire_Event. True when the bridge took it.
    bool (*PlayHandRole)(void* actor, int hand, int phase);
    // The actor's current gait and action (a rider's graph follows its bridged mount). False for an unbridged actor.
    bool (*GetLocomotion)(void* actor, FusionAnimationBridgeLocomotion* locomotion);
    // A race that flies and walks. FUSIONAB_FLIGHT_AIR takes it off and keeps it in the air. FUSIONAB_FLIGHT_GROUND lands
    // it and keeps it down, in and out of combat, until FUSIONAB_FLIGHT_FREE hands the choice back to the bridge. A save
    // load frees every actor. False for an actor that is not such a flyer.
    bool (*SetFlightHold)(void* actor, int hold);
    // A rider steers such a flyer while it cruises (fly state 2). The flyer turns toward `heading` (radians, the game's
    // heading), flies along its own heading at `speed` u/s and climbs at `climb` u/s (negative sinks). One call lasts
    // half a second, so call it every tick while steering. Without it the actor's own movement controller flies it again.
    bool (*SetFlightSteer)(void* actor, float heading, float speed, float climb);
    // kNVSE-style clip overrides (docs/animation-bridge.md "Clip overrides"). `clip` is the KF path a converted script names
    // (meshes-relative, any case or slash; a folder names all its KFs), resolved through the converter's kNVSE clip tables.
    // While enabled, the converted clip plays wherever FO4 would play a clip the KF stands in for. actor null = every actor,
    // weapon (TESObjectWEAP*) non-null = only while it is equipped; firstPerson 0 third person, 1 first person. Lasts for
    // the session, like kNVSE's. True when the path names a converted clip.
    bool (*SetClipOverride)(void* actor, void* weapon, int firstPerson, const char* clip, bool enable);
    // Plays the converted clip once on the actor (firstPerson -1 = the player's current view). True when it started.
    bool (*PlayClip)(void* actor, const char* clip, int firstPerson);
    // The clip's text keys (the source KF's, or the last SetClipTextKeys): writes up to `capacity` pairs, returns the count,
    // -1 for a path no table names. The value strings stay valid until the game exits.
    int (*GetClipTextKeys)(const char* clip, float* times, const char** values, int capacity);
    bool (*SetClipTextKeys)(const char* clip, const float* times, const char* const* values, int count);
    // A runtime TESIdleForm* that plays the converted clip as PlayClip does (kNVSE CreateIdleAnimForm); null for a path no
    // table names. Kept for the session.
    void* (*CreateClipIdle)(const char* clip, int firstPerson);
    // Registers every override registered for form `from` (a reference, weapon, base NPC or race) for form `to` too (kNVSE
    // CopyAnimationsToForm). Returns how many.
    int (*CopyClipOverrides)(void* from, void* to);
    // The KF paths the clip tables name (meshes-relative, lower case, backslashes; each once): writes up to `capacity`,
    // returns the count. The strings stay valid until the game exits. Lets a converted folder listing answer with the FNV
    // KF names its scripts then pass to the other calls.
    int (*GetClipSources)(const char** sources, int capacity);
} FusionAnimationBridgeAPI;

enum
{
    FUSIONAB_FLIGHT_FREE = 0,
    FUSIONAB_FLIGHT_AIR = 1,
    FUSIONAB_FLIGHT_GROUND = 2
};

enum
{
    FUSIONAB_HAND_START = 0,
    FUSIONAB_HAND_STOP = 1
};

typedef const FusionAnimationBridgeAPI* (*FusionAnimationBridgeGetAPI)(void);

// True when the bridge's table includes `field` (it was built with a header that has it).
#define FUSIONAB_HAS(api, field) \
    ((api) && (api)->size >= offsetof(FusionAnimationBridgeAPI, field) + sizeof(((FusionAnimationBridgeAPI*)0)->field))

#ifdef __cplusplus
}
#endif
