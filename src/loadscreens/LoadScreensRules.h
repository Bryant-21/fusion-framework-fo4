#pragma once
// Pure rules of the world load screens (src/loadscreens/LoadScreens.cpp): catalog documents, which catalog's world a
// load lands in, and which screens may show there. No RE:: types; tested by fusionframework_loadscreen_tests.
// Contract: docs/load-screens.md.
#include "../music/BattleMusicRules.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::loadscreens {

inline constexpr std::array<std::string_view, 7> kFallout4Plugins{"Fallout4.esm", "DLCRobot.esm", "DLCworkshop01.esm",
    "DLCCoast.esm", "DLCworkshop02.esm", "DLCworkshop03.esm", "DLCNukaWorld.esm"};
inline constexpr std::array<std::string_view, 1> kNewVegasPlugins{"FNV.esm"};
inline constexpr std::array<std::string_view, 1> kFallout3Plugins{"FO3.esm"};
inline constexpr std::array<std::string_view, 1> kSkyrimPlugins{"Skyrim.esm"};
inline constexpr std::array<std::string_view, 1> kStarfieldPlugins{"Starfield.esm"};
inline constexpr std::array<std::string_view, 1> kLondonPlugins{"LondonWorldSpace.esm"};

// A game whose load screens [LoadScreens] <key> = false hides everywhere. Fallout 76's are no records: Tales draws them
// and has their switch.
struct Game {
    const char* key;
    const char* name;
    std::span<const std::string_view> plugins;
};
inline constexpr std::array<Game, 6> kGames{{
    {"bFallout4", "Fallout 4", kFallout4Plugins},
    {"bNewVegas", "Fallout: New Vegas", kNewVegasPlugins},
    {"bFallout3", "Fallout 3", kFallout3Plugins},
    {"bSkyrim", "Skyrim", kSkyrimPlugins},
    {"bStarfield", "Starfield", kStarfieldPlugins},
    {"bLondon", "Fallout: London", kLondonPlugins},
}};

struct World {
    std::vector<catalog::FormKey> worldspaces;            // empty: every location the catalog's plugin owns
    std::optional<std::vector<catalog::FormKey>> screens;  // nullopt: every load screen the catalog's plugin owns
};

// One document, Data/F4SE/Plugins/FusionFramework/LoadScreens/<plugin>.json; `{}` takes every default. nullopt with
// `error` set when malformed.
inline std::optional<World> Parse(const nlohmann::json& document, std::string& error)
{
    if (!document.is_object()) {
        error = "not an object";
        return std::nullopt;
    }
    World world;
    const auto keys = [&](const char* name) -> std::optional<std::vector<catalog::FormKey>> {
        const auto list = document.find(name);
        if (list == document.end()) return std::vector<catalog::FormKey>{};
        if (!list->is_array() || list->empty()) {
            error = std::string(name) + " must be a non-empty list";
            return std::nullopt;
        }
        std::vector<catalog::FormKey> out;
        for (const auto& text : *list) {
            const auto key = text.is_string() ? battlemusic::ParseKey(text.get<std::string>()) : std::nullopt;
            if (!key) {
                error = std::string("bad entry in ") + name;
                return std::nullopt;
            }
            out.push_back(*key);
        }
        return out;
    };
    const auto worldspaces = keys("worldspaces");
    if (!worldspaces) return std::nullopt;
    world.worldspaces = *worldspaces;
    if (document.contains("screens")) {
        world.screens = keys("screens");
        if (!world.screens) return std::nullopt;
    }
    return world;
}

inline constexpr int kNoWorld = -1;

// The catalog whose world holds a load's destination, the last in load order first; kNoWorld when none does.
// `chain` is the destination location and its parents. `worldLocations[i]` holds the locations of catalog i's listed
// worldspaces; empty, catalog i claims every location its plugin owns (`owned(i, id)`).
template <class Owned>
int Destination(const std::vector<std::vector<std::uint32_t>>& worldLocations, const std::vector<std::uint32_t>& chain,
                Owned&& owned)
{
    for (int i = static_cast<int>(worldLocations.size()) - 1; i >= 0; --i) {
        const auto& listed = worldLocations[i];
        for (const auto location : chain)
            if (listed.empty() ? owned(i, location) : std::ranges::find(listed, location) != listed.end()) return i;
    }
    return kNoWorld;
}

// A screen shows only where its catalog's world is; one no catalog names (kNoWorld) only outside every claimed world.
constexpr bool Eligible(int destination, int screenCatalog) { return destination == screenCatalog; }
}
