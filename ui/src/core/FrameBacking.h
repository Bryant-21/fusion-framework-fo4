#pragma once
#include "fusionui/modern/Theme.h"

namespace fusionui::core::framebacking {
    using modern::theme::Family;

    // FO4 draws no glass behind a panel; where the vanilla clip has a shaded background the caller asks for Fo4Shade.
    constexpr int PanelFillAlpha(Family family, int glass) { return family == Family::Fallout4 ? 0 : glass; }

    // FO4's shaded background (BSUIComponent bUseShadedBackground and the menus that force it on): the HUD colour divided
    // by fShadedBackgroundDimFactor (4.5), laid over the scene by ModMenuShadow.BGEM at 0.75 in linear light. 0.6 is the
    // same look in ImGui's sRGB-space blend (fitted to a vanilla quick-loot box on the default green HUD).
    inline constexpr float kFo4ShadeDim = 4.5F, kFo4ShadeAlpha = 0.6F;
    constexpr ImU32 Fo4Shade(ImU32 ink) {
        const auto channel = [ink](int shift) { return static_cast<ImU32>(static_cast<float>((ink >> shift) & 0xFF) / kFo4ShadeDim + 0.5F); };
        const auto alpha = static_cast<ImU32>(static_cast<float>((ink >> IM_COL32_A_SHIFT) & 0xFF) * kFo4ShadeAlpha + 0.5F);
        return IM_COL32(channel(IM_COL32_R_SHIFT), channel(IM_COL32_G_SHIFT), channel(IM_COL32_B_SHIFT), alpha);
    }

    // One hint-bar choice for every screen: FO4 gets the measured bracketed bar, the rest the generic one.
    constexpr bool UsesFo4HintBar(Family family) { return family == Family::Fallout4; }
}
