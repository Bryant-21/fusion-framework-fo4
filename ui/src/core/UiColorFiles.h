#pragma once
// Saved color schemes: Data/F4SE/Plugins/FusionUI/ColorSchemes/<name>.toml, which players share.
#include "fusionui/UiColors.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::uicolors::files {
    // Reads only `key = "value"` lines, so a stranger's file cannot recurse a TOML parser. nullopt: a bad color, or none at all.
    std::optional<Scheme> Parse(std::string_view text);
    std::string Format(const Scheme& scheme);

    // A plain Windows file name of at most 40 bytes, without its extension.
    bool ValidName(std::string_view name);

    struct Entry {
        std::string name;
        Scheme scheme;
    };
    // By name; `skipped` hears each file left out and why.
    std::vector<Entry> List(const std::filesystem::path& dir, const std::function<void(std::string_view name, std::string_view why)>& skipped);
    bool Write(const std::filesystem::path& dir, std::string_view name, const Scheme& scheme);
    bool Rename(const std::filesystem::path& dir, std::string_view from, std::string_view to);
    bool Remove(const std::filesystem::path& dir, std::string_view name);
}
