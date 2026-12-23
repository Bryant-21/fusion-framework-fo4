#pragma once
// Pure rules of the battle music swap (src/music/BattleMusic.cpp): catalog documents, which catalog world claims the
// player's cell, and the pairing of FO4's battle music adds and removes. No RE:: types; tested by
// fusionframework_music_tests. Contract: docs/battle-music.md.
#include "fusionframework/PluginCatalogRules.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fusionframework::battlemusic {

// Catalog keys are "XXXXXX:Plugin.ext" (object id first), like the Pip-Boy model catalogs.
inline std::optional<catalog::FormKey> ParseKey(std::string_view text)
{
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    auto key = catalog::ParseFormKey(std::string(text.substr(colon + 1)) + ":" + std::string(text.substr(0, colon)));
    if (key && key->id > 0xFFFFFF) return std::nullopt;
    return key;
}

struct World {
    catalog::FormKey music;                     // the converted game's battle music type (MUSC)
    std::vector<catalog::FormKey> worldspaces;  // empty: every cell the catalog's plugin owns
    std::optional<catalog::FormKey> death;           // stands in for FO4's death music
    std::optional<catalog::FormKey> dungeonCleared;  // stands in for FO4's dungeon cleared music
    std::vector<std::pair<catalog::FormKey, catalog::FormKey>> swaps;  // any other music type, and what plays for it
};

// One document, Data/F4SE/Plugins/FusionFramework/BattleMusic/<plugin>.json. nullopt with `error` set when malformed.
inline std::optional<World> Parse(const nlohmann::json& document, std::string& error)
{
    const auto music = document.find("music");
    const auto key = music != document.end() && music->is_string() ? ParseKey(music->get<std::string>()) : std::nullopt;
    if (!key) {
        error = "missing or bad music";
        return std::nullopt;
    }
    World world{*key, {}};
    if (const auto list = document.find("worldspaces"); list != document.end()) {
        if (!list->is_array() || list->empty()) {
            error = "worldspaces must be a non-empty list";
            return std::nullopt;
        }
        for (const auto& text : *list) {
            const auto worldspace = text.is_string() ? ParseKey(text.get<std::string>()) : std::nullopt;
            if (!worldspace) {
                error = "bad worldspace";
                return std::nullopt;
            }
            world.worldspaces.push_back(*worldspace);
        }
    }
    for (auto [name, slot] : {std::pair{"death", &world.death}, std::pair{"dungeonCleared", &world.dungeonCleared}}) {
        const auto text = document.find(name);
        if (text == document.end()) continue;
        *slot = text->is_string() ? ParseKey(text->get<std::string>()) : std::nullopt;
        if (!*slot) {
            error = std::string("bad ") + name;
            return std::nullopt;
        }
    }
    if (const auto swaps = document.find("swaps"); swaps != document.end()) {
        if (!swaps->is_object()) {
            error = "swaps must be an object";
            return std::nullopt;
        }
        for (const auto& [from, to] : swaps->items()) {
            const auto fromKey = ParseKey(from);
            const auto toKey = to.is_string() ? ParseKey(to.get<std::string>()) : std::nullopt;
            if (!fromKey || !toKey) {
                error = "bad swap " + from;
                return std::nullopt;
            }
            world.swaps.emplace_back(*fromKey, *toKey);
        }
    }
    return world;
}

// A world that lists worldspaces claims the exterior cells of those worldspaces. One that lists none claims every
// interior cell and every exterior worldspace its plugin owns. `owned` tells whether a
// form id belongs to the catalog's plugin; `worldspace` is 0 for an interior.
template <class Owned>
bool Claims(const std::vector<std::uint32_t>& worldspaces, bool exterior, std::uint32_t cell, std::uint32_t worldspace,
            Owned&& owned)
{
    if (!exterior) return worldspaces.empty() && owned(cell);
    if (!worldspace) return false;
    return worldspaces.empty() ? owned(worldspace) : std::ranges::find(worldspaces, worldspace) != worldspaces.end();
}

// BSMusicEvent::MUSIC_MESSAGE_TYPE.
enum Message : std::uint32_t { kAdd = 0, kRemove = 1, kRemoveImmediate = 2, kPause = 3, kUnpause = 4 };

// FO4 adds its battle music type when a fight starts and removes it when the fight ends or a save loads. A catalog type
// stands in from that add until the matching remove, so the remove reaches the type that was added even after the
// player changed worlds.
template <class Type>
class Swap {
public:
    // The type an event for `type` should carry. `choose` runs once per add: the stand-in, or nullptr for FO4's own.
    template <class Choose>
    const Type* Translate(const Type* type, std::uint32_t message, const Type* battle, Choose&& choose)
    {
        if (!type || type != battle) return type;
        // A choice of FO4's own music holds for the fight too, so a later add never switches tracks mid-fight.
        if (message == kAdd && !std::exchange(chosen_, true)) standIn_ = choose();
        const Type* carried = standIn_ ? standIn_ : type;
        if (message == kRemove || message == kRemoveImmediate) standIn_ = nullptr, chosen_ = false;
        return carried;
    }

private:
    const Type* standIn_{};
    bool chosen_{};
};
}
