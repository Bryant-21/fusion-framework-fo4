#pragma once
#include <array>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace fusionui::kit {
    struct IconRect {
        float u0{}, v0{}, u1{}, v1{};
    };

    struct IconEntry {
        bool tintable{};
        bool mask{};                        // white single-colour shape, drawn in the bright tint
        bool monochrome{};
        bool alphaMask{};
        bool shadow = true;
        float aspect = 1.0F;
        float aperture{};
        bool luminanceMask{};
        IconRect clip{0, 0, 1, 1};
        // The part of the cell the art covers: a quad over the rest would be transparent, yet the HUD layout sizes parts by
        // their vertices.
        IconRect content{0, 0, 1, 1};
        struct Layer { IconRect shape, bounds; };
        std::vector<Layer> layers;
        std::array<IconRect, 4> bands{};   // shadow, dim, mid, bright
        IconRect shape{};
    };

    struct IconAtlasData {
        std::string texture;
        int width{};
        int height{};
        struct KeyHash {
            using is_transparent = void;
            std::size_t operator()(std::string_view key) const noexcept { return std::hash<std::string_view>{}(key); }
        };
        std::unordered_map<std::string, IconEntry, KeyHash, std::equal_to<>> icons;
    };

    std::optional<IconAtlasData> ParseIconAtlas(std::string_view json);
}
