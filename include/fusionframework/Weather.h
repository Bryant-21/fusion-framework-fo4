#pragma once
// Snow, dust, ash and radiation in the air, storms seen from far away and lightning (docs/weather.md). FusionFramework.dll draws them;
// the game's own weather, sounds and light stay the caller's. Get() answers from kPostLoad on, and null with a
// FusionFramework.dll that has no weather effects.
#include "Api.h"

#include <span>

namespace fusionframework::weather {
// Rain falls from the game's own weathers; here it only fills storms. Acid rain and a hurricane's rain are drawn here too, on
// top of the game's. A tornado only is a Storm.
enum class Kind : std::uint32_t { snow, blowingSnow, dust, sand, ash, radiation, rain, acid, tornado, hurricane, total };

// What is in the air around the player. Nothing falls indoors or under a roof.
struct Fall {
    Kind kind{};
    float intensity = 1;      // 0 to 1
    float wind[2]{};          // east and north, units a second; 0, 0 takes the current weather's wind
    float haze = 1;           // how much the kind closes the view, 0 to 1; 0 inside a storm, which brings its own
    std::uint32_t color = 0;  // 0x00BBGGRR; 0 is the kind's own
};

// A storm standing in a worldspace. Snow, rain and acid hang from a cloud; dust, sand, ash and radiation stand on the ground. A
// hurricane winds its arms around a clear eye, kEye of its radius. A tornado reaches from `base` down to `ground`; `radius` is
// half its width up there.
struct Storm {
    double x, y;              // centre
    float radius;             // units, 4096 to a cell
    float ground, base, top;  // heights: where its foot ends, the underside of its cloud, and its crown
    Kind kind{};
    float density = 1;        // 0 to 1
    float wind[2]{};          // the way it leans and churns, units a second
    std::uint32_t seed = 0;   // the same seed always has the same shape
    std::uint32_t color = 0;  // as for Fall
    float flashes = 0;        // lightning, a minute
};
inline constexpr std::size_t kMaxStorms = 24, kMaxFunnels = 8;  // the nearest are drawn; tornadoes count apart
inline constexpr float kEye = 0.08f;

// Lightning from a cloud to the ground. It lasts for a moment and lights the land around it. Thunder and harm stay the caller's.
struct Bolt {
    double x, y;           // where it strikes
    float ground, top;     // heights: there, and in the cloud
    float power = 1;       // 0 to 1
    float warning = 0;     // seconds of sparks at its foot before it comes
    std::uint32_t seed = 0;
};

struct Api {
    std::uint32_t size;
    // Any thread. `owner` names the caller, which has one fall at a time; null stops it. A change fades over `seconds`.
    void (*SetFall)(const char* owner, const Fall* fall, float seconds);
    // Any thread. Replaces the caller's storms at once, so send them again as they drift. They show while the player is in
    // `world`, a worldspace's FormID.
    void (*SetStorms)(const char* owner, std::uint32_t world, std::span<const Storm> storms);
    // Any thread. Shows while the player is in `world`. Ask FUSIONFRAMEWORK_API_HAS(api, Strike) first. A table with it also knows
    // the kinds acid, tornado and hurricane; an older one ignores them.
    void (*Strike)(std::uint32_t world, const Bolt& bolt);
};
inline constexpr auto kApi = "FusionFramework.Weather";
inline const Api* Get() { return api::Find<Api>(kApi); }
}
