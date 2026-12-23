#pragma once
// The player's own fonts in every Fusion window, per area (Area): FusionUI.toml [Style] sFont for text, sHeadingFont
// for headings and bold text (empty follows sFont) and sTerminalFont for terminals, each a file in
// Data/Interface/Fusion/Fonts/ or "fusion:" and a font Fusion ships, drawn at its scale key. Read once at launch:
// windows keep the font pointers they were built with.
#include <array>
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

    // A shipped font's prefix in sFont. A player's file name cannot contain ':', so old values keep their meaning.
    inline constexpr std::string_view kShippedPrefix = "fusion:";
    struct ShippedFont {
        std::string_view file, label;
        bool mono = false;
    };
    // Shipped faces with a whole Latin alphabet: text faces, and monospace ones offered for terminals. Left out:
    // Font Awesome (icons) and the FusionUI-CJK subsets (no full Latin alphabet).
    inline constexpr std::array kShipped{
        ShippedFont{"Roboto-Regular.ttf", "Roboto"},
        ShippedFont{"Roboto-Bold.ttf", "Roboto Bold"},
        ShippedFont{"RobotoCondensed-Regular.ttf", "Roboto Condensed"},
        ShippedFont{"RobotoCondensed-Bold.ttf", "Roboto Condensed Bold"},
        ShippedFont{"Barlow-SemiBold.ttf", "Barlow SemiBold"},
        ShippedFont{"BreeSerif-Regular.ttf", "Bree Serif"},
        ShippedFont{"Cabin-Bold.ttf", "Cabin Bold"},
        ShippedFont{"ChakraPetch-Light.ttf", "Chakra Petch Light"},
        ShippedFont{"Jost-Light.ttf", "Jost Light"},
        ShippedFont{"Jost-Medium.ttf", "Jost Medium"},
        ShippedFont{"Railway.otf", "Railway"},
        ShippedFont{"FusionTerminalMono-Regular.ttf", "Fusion Terminal Mono", true},
        ShippedFont{"PTMono-Regular.ttf", "PT Mono", true},
        ShippedFont{"Inconsolata-Medium.ttf", "Inconsolata", true},
        ShippedFont{"DejaVuSansMono.ttf", "DejaVu Sans Mono", true},
    };

    // Each area is one font slot of the styles: the regular text faces, the bold ones (headings, labels, buttons) and
    // the terminal face (terminals, holotapes, hacking; the whole Fallout 3 / New Vegas style draws with it too).
    enum class Area { Text, Headings, Terminal };
    struct AreaKeys {
        std::string_view file, scale;
        bool mono;
    };
    inline constexpr std::array kAreas{AreaKeys{"sFont", "fFontScale", false}, AreaKeys{"sHeadingFont", "fHeadingFontScale", false},
                                       AreaKeys{"sTerminalFont", "fTerminalFontScale", true}};
    inline constexpr const AreaKeys& KeysOf(Area area) { return kAreas[static_cast<std::size_t>(area)]; }

    // One picker entry: `value` is what sFont saves.
    struct Font {
        std::string value, label;
    };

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
    // The shipped fonts for `mono` (terminal) or text areas found in `shippedDir` (AssetDir()/fonts), then
    // List(playerDir): a player's font may be either.
    std::vector<Font> Available(const std::filesystem::path& shippedDir, const std::filesystem::path& playerDir, bool mono = false);
    // How the picker shows a saved sFont: a shipped font's name, else the value itself.
    std::string Label(std::string_view value);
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

    // sFont / fFontScale: a shipped font from kShipped in `shippedDir`, else a file in `playerDir`. Applied only for a
    // well-formed font that covers Latin. Glyphs it lacks (Cyrillic, Polish, CJK, symbols) still come from the
    // style's faces merged under it.
    Choice Resolve(std::string_view name, double scale, const std::filesystem::path& playerDir, const std::filesystem::path& shippedDir);
}
