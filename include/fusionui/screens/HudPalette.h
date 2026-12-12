#pragma once
#include "fusionui/Colorblind.h"
#include "fusionui/UiColors.h"

#include <imgui.h>

namespace fusionui::screens::hud {
    // HUD inks; menus that sit on the HUD layer (wheel, death screen) take them too.
    struct Palette {
        ImU32 hud = IM_COL32(255, 219, 119, 255);     // player HUD colour (default cream)
        ImU32 header = IM_COL32(244, 174, 54, 255);   // quest titles, tracker icons
        ImU32 hostile = IM_COL32(245, 113, 89, 255);  // rads, enemies, negative effects
        ImU32 friendly = IM_COL32(247, 204, 93, 255);
    };

    // The role inks under a colorblind palette (colorblind::Current() for the player's); the HUD colour stays.
    constexpr Palette Recolored(Palette palette, const colorblind::Palette* colors) {
        palette.header = Recolor(colors, colorblind::Role::Quest, palette.header);
        palette.hostile = Recolor(colors, colorblind::Role::Hostile, palette.hostile);
        palette.friendly = Recolor(colors, colorblind::Role::Friendly, palette.friendly);
        return palette;
    }

    // The inks above under the Custom color scheme.
    inline ImU32 EnemyInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Enemy, palette.hostile); }
    inline ImU32 FriendlyInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Friendly, palette.friendly); }
    inline ImU32 WarningInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Warning, palette.hostile); }
    inline ImU32 RadsInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Rads, palette.hostile); }
    inline ImU32 HealthInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Health, palette.hud); }
    inline ImU32 ApInk(const Palette& palette) { return uicolors::Color(uicolors::Role::Ap, palette.hud); }
}
