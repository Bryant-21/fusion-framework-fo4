#pragma once
#include "core/FontOverride.h"
#include "fusionui/Common.h"

namespace fusionui::common {
    // An area's font as the first Fusion window of this launch resolved it; Headings without its own is Text's.
    const core::fontoverride::Choice& LaunchFont(core::fontoverride::Area area);
    const core::fontoverride::Choice& LaunchFont();  // Area::Text
    // LoadFont for a text face (not monospace or icons): when LaunchFont() applied, the player's font comes first and
    // `file`, then `merge`, draw what it lacks.
    ImFont* LoadTextFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale = 1.0F);
    // `heading`: a bold face, which takes the Headings area's font.
    ImFont* LoadTextFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale, bool heading);
    // LoadFont with `letters`, at `lettersScale`, supplying the letters `file` lacks (not symbols).
    ImFont* LoadMonoFont(const std::filesystem::path& file, const std::filesystem::path& letters, float lettersScale, std::span<const FontMerge> merge);
    // LoadMonoFont for the terminal face: when the Terminal area's font applied it comes first, and `file`, then
    // `letters`, then `merge`, draw what it lacks.
    ImFont* LoadTerminalFont(const std::filesystem::path& file, const std::filesystem::path& letters, float lettersScale, std::span<const FontMerge> merge);
}
