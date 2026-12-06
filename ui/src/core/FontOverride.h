#pragma once
// The player's own font in every Fusion window: FusionUI.toml [Style] sFont, a file in Data/Interface/Fusion/Fonts/,
// drawn at fFontScale. Read once at launch: windows keep the font pointers they were built with.
#include <concepts>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::fontoverride {
    inline constexpr std::string_view kFileKey = "sFont";
    inline constexpr std::string_view kScaleKey = "fFontScale";
    inline constexpr float kMinScale = 0.5F, kMaxScale = 2.0F;

    enum class Status { Default, Applied, Missing, Unreadable, NoLatin };

    struct Choice {
        std::string name;            // sFont as saved; empty draws the style's own fonts
        std::filesystem::path file;  // set when Applied
        float scale = 1.0F;
        Status status = Status::Default;
    };

    // Data/Interface/Fusion/Fonts/, from AssetDir() (Data/F4SE/Plugins/FusionUI/).
    std::filesystem::path FontDir(const std::filesystem::path& assetDir);
    // A bare .ttf / .otf / .ttc file name (any case); a name with a folder in it is not one.
    bool IsFontName(std::string_view name);
    float ClampScale(double scale);
    // The font files in `dir` (UTF-8 names), sorted; empty when it does not exist.
    std::vector<std::string> List(const std::filesystem::path& dir);
    // A whole TrueType, CFF OpenType or collection file whose tables lie inside it and include the ones the rasterizer
    // reads. The rasterizer trusts the file, so nothing that fails this reaches it.
    bool WellFormed(std::span<const char> bytes);

    // Every Fusion string has Latin letters or digits: a font without them (symbols, icons, a broken cmap) would leave
    // the text to the fallback faces.
    template <std::predicate<char32_t> Has>
    bool CoversLatin(Has&& has) {
        for (char32_t c = U'0'; c <= U'9'; ++c)
            if (!has(c)) return false;
        for (char32_t c = U'A'; c <= U'Z'; ++c)
            if (!has(c) || !has(c + (U'a' - U'A'))) return false;
        return true;
    }
    // The font's own glyphs, read through an atlas of its own so no window's atlas changes.
    bool CoversLatin(std::span<const char> bytes);

    // sFont / fFontScale against `dir`: Applied only for a well-formed font that covers Latin. Glyphs it lacks
    // (Cyrillic, Polish, CJK, symbols) still come from the style's faces merged under it.
    Choice Resolve(std::string_view name, double scale, const std::filesystem::path& dir);
}
