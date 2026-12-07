#pragma once
// Pure rules of the race origins (src/origins/Origins.cpp). No RE:: types; tested by fusionframework_origin_tests.
// Contract: docs/origins.md. Catalogs are untrusted: a plugin may only hand out its own factions and spells.
#include "../music/BattleMusicRules.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::origins {

struct Definition {
    std::string key;
    nlohmann::json data;
    std::optional<catalog::FormKey> marker;
    std::array<float, 2> height{1.0F, 1.0F};  // male, female
    std::vector<catalog::FormKey> abilities;
};

inline constexpr std::size_t kMaxId = 64;
inline constexpr std::size_t kMaxAbilities = 16;

inline bool IsValidId(std::string_view id)
{
    return !id.empty() && id.size() <= kMaxId && std::ranges::all_of(id, [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
    });
}

// The usable origins of one document, Origins/<plugin>.json; each skipped entry adds a line to `errors`.
inline std::vector<Definition> Parse(std::string_view plugin, const nlohmann::json& document, std::vector<std::string>& errors)
{
    const auto owner = catalog::LowerAscii(plugin);
    const auto own = [&](const nlohmann::json& value) -> std::optional<catalog::FormKey> {
        const auto key = value.is_string() ? battlemusic::ParseKey(value.get<std::string>()) : std::nullopt;
        return key && key->plugin == owner ? key : std::nullopt;
    };
    const auto list = document.is_object() ? document.find("origins") : document.end();
    if (!document.is_object() || list == document.end() || !list->is_array()) {
        errors.emplace_back("no origins list");
        return {};
    }
    std::vector<Definition> out;
    for (const auto& entry : *list) {
        const auto text = [&](const char* name) -> std::string {
            const auto found = entry.is_object() ? entry.find(name) : entry.end();
            return entry.is_object() && found != entry.end() && found->is_string() ? found->get<std::string>() : std::string{};
        };
        const auto id = text("id");
        if (!IsValidId(id) || text("name").empty()) {
            errors.emplace_back("an origin without a valid id and name");
            continue;
        }
        Definition definition{.key = owner + '/' + id, .data = entry};
        if (std::ranges::contains(out, definition.key, &Definition::key)) {
            errors.emplace_back("duplicate origin " + id);
            continue;
        }
        if (const auto marker = entry.find("marker"); marker != entry.end()) definition.marker = own(*marker);
        if (const auto height = entry.find("height"); height != entry.end() && height->is_object())
            for (const auto& [name, slot] : {std::pair{"male", 0}, std::pair{"female", 1}})
                if (const auto value = height->find(name); value != height->end() && value->is_number())
                    if (const auto h = value->get<double>(); h >= 0.5 && h <= 1.5) definition.height[slot] = static_cast<float>(h);
        if (const auto abilities = entry.find("abilities"); abilities != entry.end() && abilities->is_array())
            for (const auto& value : *abilities)
                if (const auto key = own(value); key && definition.abilities.size() < kMaxAbilities) definition.abilities.push_back(*key);
        out.push_back(std::move(definition));
    }
    return out;
}
}
