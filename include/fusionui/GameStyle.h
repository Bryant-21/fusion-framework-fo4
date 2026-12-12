#pragma once
// The game style every Fusion window draws in (the HUD, the map, gameplay menus): FusionUI.toml [Style], set from
// Fusion Settings, the HUD's or the map's options. Separate from the tool windows' appearance (modern::theme).
#include "fusionui/Colorblind.h"
#include "fusionui/UiColors.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/screens/Style.h"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace fusionui::gamestyle {
    inline constexpr std::string_view kSection = "Style";

    // auto|fo76|fo76minimal|fo4|london|fnv|fo3|skyrim|starfield; hud|dark|fo76|starfield|custom; "auto" or RRGGBB.
    // Its layout is shared with released plugins through Saved() / Save(): [Style] sColorblind is colorblind::Saved().
    struct Choice {
        std::string style = "auto";
        bool followsPipboy = true;
        std::string colorScheme = "hud";
        std::string highlight = "auto";
        bool operator==(const Choice&) const = default;
    };

    struct Option {
        std::string_view value, label;
    };
    inline constexpr std::array kStyles{Option{"auto", "Automatic"}, Option{"fo76", "Fallout 76"}, Option{"fo76minimal", "Fallout 76 Minimal"},
                                        Option{"fo4", "Fallout 4"}, Option{"london", "Fallout: London"},
                                        Option{"fnv", "Fallout 3 / New Vegas"}, Option{"skyrim", "Skyrim"},
                                        Option{"starfield", "Starfield"}};
    inline constexpr std::array kColorSchemes{Option{"hud", "HUD Color"}, Option{"dark", "Dark"}, Option{"fo76", "Fallout 76"},
                                              Option{"starfield", "Starfield"}, Option{uicolors::kSchemeName, "Custom"}};
    // [Style] sColorblind: off, then colorblind::kPalettes.
    inline constexpr auto kColorblindModes = [] {
        std::array<Option, colorblind::kPalettes.size() + 1> modes{Option{"off", "Off"}};
        for (std::size_t i = 0; i < colorblind::kPalettes.size(); ++i) modes[i + 1] = {colorblind::kPalettes[i].id, colorblind::kPalettes[i].label};
        return modes;
    }();

    // FusionUI.toml [Style] (sStyle, bStyleFollowsPipboy, sColorScheme, sHighlightColor), re-read at most once a second;
    // any thread.
    Choice Saved();
    // Whether FusionUI.toml has a [Style] table yet.
    bool Stored();
    void Save(const Choice& choice);

    // The style of the game a plugin is, by name: the converted masters BACUP writes, their source names and Fallout:
    // London's. Empty for Fallout 4 and anything else.
    constexpr std::string_view PluginGameStyle(std::string_view plugin) {
        constexpr std::pair<std::string_view, std::string_view> kGames[]{
            {"seventysix.esm", "fo76"},  {"fnv.esm", "fnv"},         {"falloutnv.esm", "fnv"}, {"fo3.esm", "fnv"},
            {"fallout3.esm", "fnv"},     {"skyrim.esm", "skyrim"},   {"oblivion.esm", "skyrim"}, {"starfield.esm", "starfield"},
            {"londonworldspace.esm", "london"}};
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        for (const auto& [name, style] : kGames)
            if (name.size() == plugin.size() && std::ranges::equal(name, plugin, {}, {}, lower)) return style;
        return {};
    }
    // The game of the plugin that defines the player's cell (its worldspace outdoors): its own name, else its first
    // master that names a game, so a converted New Vegas mod's worlds are New Vegas's. Empty: a Fallout 4 world.
    template <class Masters>
    constexpr std::string_view WorldStyleOf(std::string_view plugin, const Masters& masters) {
        if (const auto style = PluginGameStyle(plugin); !style.empty()) return style;
        for (const std::string_view master : masters)
            if (const auto style = PluginGameStyle(master); !style.empty()) return style;
        return {};
    }

    // "auto" follows the converted game the player is in (worldStyle), then the fitted Pip-Boy model's style
    // (followsPipboy), then a mod's style, else fo76.
    constexpr std::string_view ResolveStyleName(std::string_view setting, bool followsPipboy, std::string_view pipboyStyle,
                                                std::string_view providerStyle, std::string_view worldStyle = {}) {
        if (setting == "auto" && !worldStyle.empty()) return worldStyle;
        if (setting == "auto" && followsPipboy) setting = pipboyStyle;
        if (setting != "auto" && !setting.empty()) return setting;
        return providerStyle.empty() ? "fo76" : providerStyle;
    }
    // sColorScheme as the Fallout 76 styles' scheme; Starfield draws as Dark (its white over the Fallout 76 style's dark backers).
    constexpr fo76::theme::ColorScheme ParseColorScheme(std::string_view value) {
        using fo76::theme::ColorScheme;
        return value == "fo76" ? ColorScheme::Fo76 : value == "dark" || value == "starfield" ? ColorScheme::Dark : ColorScheme::Hud;
    }
    // sColorScheme starfield: Starfield's white replaces the HUD colour in every style.
    constexpr bool StarfieldScheme(std::string_view value) { return value == "starfield"; }
    // sHighlightColor: opaque RRGGBB, 0 for automatic (anything that is not six hex digits).
    constexpr ImU32 ParseHighlight(std::string_view value) {
        if (value.size() != 6) return 0;
        ImU32 rgb = 0;
        for (const char c : value) {
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return 0;
            rgb = rgb << 4 | static_cast<ImU32>(digit);
        }
        return IM_COL32(rgb >> 16 & 0xFF, rgb >> 8 & 0xFF, rgb & 0xFF, 255);
    }

    struct Resolved {
        modern::theme::Family family = modern::theme::Family::Fallout76;
        bool minimal = false;  // fo76minimal: the Fallout 76 family under its compact layout
        fo76::theme::ColorScheme scheme = fo76::theme::ColorScheme::Hud;  // for Fallout 76 family drawing
        bool starfield = false;
        ImU32 highlight = 0;
        bool london = false;  // london: the Fallout 4 family in London's type (SetLondonType)
    };
    inline Resolved Resolve(const Choice& choice, std::string_view pipboyStyle, std::string_view providerStyle = {},
                            std::string_view worldStyle = {}) {
        const auto name = ResolveStyleName(choice.style, choice.followsPipboy, pipboyStyle, providerStyle, worldStyle);
        const bool minimal = name == "fo76minimal";
        return {screens::GameFamily(minimal ? "fo76" : name), minimal, ParseColorScheme(choice.colorScheme),
                StarfieldScheme(choice.colorScheme), ParseHighlight(choice.highlight), name == "london"};
    }

    // The london style draws the Fallout 4 family in London's type (Railway, Cabin Bold) instead of Roboto Condensed.
    // Process-wide like the other theme stores: each client sets it from its resolved style before it draws.
    void SetLondonType(bool london);
    // Whether this context draws London's type now: SetLondonType on and the context in the Fallout 4 family.
    bool LondonType();

    // The worn Pip-Boy model's catalog style (the framework's Pip-Boy registry publishes it; empty for none).
    void SetFittedPipboyStyle(std::string_view style);
    std::string FittedPipboyStyle();
    // The world style source Current() asks (fusionframework::world::Style; the engine side sets it, previews have none).
    void SetWorldStyleSource(std::string_view (*source)());
    // The style the HUD draws in: Saved() resolved through the world and the worn Pip-Boy (FusionHUD adds its providers'
    // style).
    Resolved Current();
}
