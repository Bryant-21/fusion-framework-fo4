#pragma once
#include "fusionframework/Config.h"

#include <optional>
#include <string_view>

namespace fusionframework::denseland {
// Whether a loaded Fusion Shaders that registered no drawer draws dense land itself, from its F4FS.toml (nullopt = no file). Without a readable file
// it is either on its first start, whose presets turn dense land on, or a build older than the TOML: assume it does.
inline bool F4fsDrawsDenseLand(std::optional<std::string_view> toml)
{
    if (!toml) return true;
    std::string error;
    const auto document = config::Document::TryParse(*toml, &error);
    return !error.empty() || document.GetBool("Terrain.Dense", "bEnabled", false) || document.GetBool("EnhancedLand", "bEnabled", false);
}
}
