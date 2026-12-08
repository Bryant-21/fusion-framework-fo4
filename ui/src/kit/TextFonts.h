#pragma once
#include "core/FontOverride.h"
#include "fusionui/Common.h"

namespace fusionui::common {
    // [Style] sFont as the first Fusion window of this launch resolved it.
    const core::fontoverride::Choice& LaunchFont();
    // LoadFont for a text face (not monospace or icons): when LaunchFont() applied, the player's font comes first and
    // `file`, then `merge`, draw what it lacks.
    ImFont* LoadTextFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale = 1.0F);
    // LoadFont with `letters`, at `lettersScale`, supplying the letters `file` lacks (not symbols).
    ImFont* LoadMonoFont(const std::filesystem::path& file, const std::filesystem::path& letters, float lettersScale, std::span<const FontMerge> merge);
}
