#pragma once
// Light LOD's plugin walk: every placed light in a set of worldspaces across the load order. The last plugin to write a
// reference wins wherever its record sits, so one moved into an interior or another world is out. Deleted lights and those
// under a cell's water or a placed water plane are dropped. File reads only.
#include "Rules.h"

#include <filesystem>
#include <functional>
#include <stop_token>
#include <string>
#include <unordered_map>
#include <vector>

namespace fusionframework::lightlod {
// One form, whichever plugin names it: the defining plugin's place in Load::plugins, and the local form ID.
struct FormKey {
    static constexpr std::uint32_t kNone = ~0u;
    std::uint32_t plugin = kNone;
    std::uint32_t id = 0;
    bool operator==(const FormKey&) const = default;
    explicit operator bool() const { return plugin != kNone; }
};

struct FormKeyHash {
    std::size_t operator()(const FormKey& key) const noexcept
    {
        return std::hash<std::uint64_t>{}((static_cast<std::uint64_t>(key.plugin) << 32) | key.id);
    }
};

template <class T>
using FormMap = std::unordered_map<FormKey, T, FormKeyHash>;

// A LIGH record's part of a lamp.
struct LightBase {
    std::uint32_t formId = 0;
    std::uint32_t color = 0;  // 0x00BBGGRR
    std::uint32_t flags = 0;
    float radius = 0;
    float fade = 1;
};

struct ScannedWorld {
    FormKey key;
    float water;  // default water height; NaN: unknown, which hides nothing
};

struct Load {
    std::vector<std::filesystem::path> plugins;  // load order
    std::vector<ScannedWorld> worlds;
    FormMap<LightBase> lights;
    FormMap<WaterBounds> waters;  // activators with a water type
};

struct PlacedLight {
    FormKey ref, base, parent;  // parent: the enable parent, if any
    std::uint32_t world = 0;    // in Load::worlds
    float pos[3]{};
    float radius = 0;  // XRDS; 0 = the base's
    bool parentOpposite = false;
    bool startsOff = false;  // initially disabled, with something in the game that can switch it on
    // A switchable water plane over the light: it shows only while that is off.
    FormKey water, waterParent;
    bool waterParentOpposite = false;
};

struct ScanResult {
    std::vector<PlacedLight> lights;  // by reference
    std::size_t references = 0;       // read in the worlds
    std::size_t underwater = 0;       // left out
    std::size_t drainable = 0;        // kept under switchable water
    std::string error;                // the first plugin that could not be read; the others still count
};

[[nodiscard]] ScanResult ScanPlacedLights(const Load& load, std::stop_token stop = {});
}
