#pragma once

#include "fusionui/Crosshairs.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <vector>

namespace fusionui::core::crosshairs {
    inline constexpr std::array<std::string_view, 6> Games{"fo4", "fo76", "skyrim", "starfield", "fo3", "fnv"};
    inline constexpr std::size_t MaxKeyLength = 96;

    bool ValidGame(std::string_view game);
    bool ValidKey(std::string_view key);
    std::string CustomKey(std::string_view game, std::string_view filename);
    struct Catalog {
        std::vector<fusionui::crosshairs::Entry> entries;
        std::vector<std::string> warnings;
    };
    Catalog Parse(const nlohmann::json& document);
    const fusionui::crosshairs::Entry* Resolve(std::span<const fusionui::crosshairs::Entry> entries,
                                          std::string_view choice, std::string_view game);

    // Built-in art as even-odd polygons in viewBox units (0-100), from assets/crosshairs/shapes.json.
    using Contours = std::vector<std::vector<float>>;  // x0, y0, x1, y1, ...
    std::vector<std::pair<std::string, Contours>> ParseShapes(const nlohmann::json& document);
    // Square texture side for a picture drawn `pixels` wide: steps of 2^(1/4) from 32 to 2896, never below `pixels`
    // inside that range, so a growing reticle re-rasterizes only every ~19%.
    int RasterBucket(float pixels);
    // Anti-aliased even-odd coverage (row-major, `size` x `size`) of `contours` scaled by `size` / 100.
    std::vector<std::uint8_t> Rasterize(const Contours& contours, int size);
}
