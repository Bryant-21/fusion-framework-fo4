#pragma once
// Light LOD: at night, lamps too far away for the game to draw glow as small points (docs/light-lod.md). FusionFramework.dll
// reads the placed lamps from the load order and draws them. A mod that joins worldspaces says where each one lies on a map
// of its own and adds lamps no record places; a renderer that knows a better point of the frame draws them there.
// Get() answers from kPostLoad on, and null with a FusionFramework.dll that has no Light LOD.
#include "Api.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace fusionframework::lightlod {
// Units are the game's, 4096 to a cell. Places on the map are doubles: a float loses whole units a few hundred cells out.
struct World {
    std::uint32_t id;    // FormID; worldspaces that use its LOD come along (Diamond City with the Commonwealth)
    double origin[3]{};  // where its origin lies on the map
    // Only its lamps in here show, in its own coordinates. New bounds read the load order again, a new origin does not.
    float west = -std::numeric_limits<float>::max(), south = west, east = std::numeric_limits<float>::max(), north = east;
    bool placesTiles = false;  // its cells place the tiles' lamps as they load, so those leave there
};

// From a worldspace of the map all of its lamps show. From any other one, only its own.
struct Scene {
    std::span<const World> worlds;
    float distance = 0;  // how far they show, where that is further than the player's setting
};

struct Lamp {
    float x, y, z;         // from the tile's corner
    float radius;          // the light's reach; it sizes the glow around the point
    std::uint32_t color;   // 0x00BBGGRR, as in a light record
    float fade = 1;        // brightness, as in a light record
};

struct Settings {
    bool enabled = true;
    float brightness = 1;
    float size = 1;
    float maxDistance = 250000;
};

struct Range {
    float min, max;
};
inline constexpr Range kBrightnessRange{0, 8}, kSizeRange{0.25F, 4}, kMaxDistanceRange{20000, 500000};

[[nodiscard]] inline Settings Sanitize(Settings settings)
{
    const auto clamp = [](float& value, Range range, float fallback) {
        value = std::isfinite(value) ? std::clamp(value, range.min, range.max) : fallback;
    };
    clamp(settings.brightness, kBrightnessRange, Settings{}.brightness);
    clamp(settings.size, kSizeRange, Settings{}.size);
    clamp(settings.maxDistance, kMaxDistanceRange, Settings{}.maxDistance);
    return settings;
}

// One placed light, known by its record alone: its reference may not be loaded.
struct Candidate {
    const char* plugin;     // defines the reference; lower case
    std::uint32_t id;       // the reference's local FormID
    std::uint32_t light;    // FormID of its light
    std::uint32_t world;    // FormID of its worldspace
    const float* position;  // three floats, in its worldspace
};

struct Renderer {
    // Optional, on the game thread before each read of the load order; wantsLamp then runs on another thread.
    void (*beforeScan)() = nullptr;
    // Optional. `wanted` is the usual answer: only a specular light is a lamp. Not asked about lights that are off by default.
    bool (*wantsLamp)(const Candidate& light, bool wanted) = nullptr;
};

struct Api {
    std::uint32_t size;
    // At kGameDataReady or later, again whenever a worldspace moves on the map. The first call starts reading the lamps in
    // the background, so call it early.
    void (*SetScene)(const Scene& scene);
    // Any thread. A tile's corner is a place on the map. Setting a key again replaces its lamps.
    void (*SetTile)(std::uint64_t key, double x, double y, std::span<const Lamp> lamps);
    void (*RemoveTile)(std::uint64_t key);

    // For a renderer. At kPostLoad: from now on it calls Draw, its settings count and FusionFramework.dll hooks nothing.
    void (*Attach)(const Renderer& renderer);
    void (*Configure)(const Settings& settings);
    // Adds the lamps to the main HDR target: after everything the scene's depth covers, before upscaling, bloom and tone mapping.
    void (*Draw)();
    void (*DeviceLost)();
};
inline constexpr auto kApi = "FusionFramework.LightLOD";
inline const Api* Get() { return api::Find<Api>(kApi); }
}
