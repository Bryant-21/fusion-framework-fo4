#pragma once
#include "fusionui/modern/Theme.h"

#include <algorithm>
#include <array>

namespace fusionui::core::framebacking {
    using modern::theme::Family;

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

    // FO3 / FNV's panel backing is Interface\Shared\Background\solid_black.dds stretched 30-35 menu units past the brackets
    // (dialog_menu.xml): clear at its own edge, its alpha rising in an S (close to smoothstep) to solid. On the vanilla
    // dialogue box, in 720-stage units, it starts kClassicOutset outside the brackets, is about 3/4 dark at them and solid
    // 12 inside them; every box gets that same edge, so the shadow always reaches its brackets.
    inline constexpr float kClassicOutset = 24, kClassicRamp = 36;
    inline constexpr int kClassicBands = 6;  // per ramp, enough for the vertex gradient to follow the S
    struct ClassicRamp {
        std::array<float, 2 * (kClassicBands + 1)> at, weight;
    };
    // Ramps over `ramp` at each end of [lo, hi], at most half its length.
    inline ClassicRamp ClassicRampStops(float lo, float hi, float ramp) {
        ramp = std::min(ramp, (hi - lo) / 2);
        ClassicRamp stops{};
        const int last = static_cast<int>(stops.at.size()) - 1;
        for (int i = 0; i <= kClassicBands; ++i) {
            const float t = static_cast<float>(i) / kClassicBands;
            stops.at[i] = lo + ramp * t;
            stops.at[last - i] = hi - ramp * t;
            stops.weight[i] = stops.weight[last - i] = t * t * (3 - 2 * t);
        }
        return stops;
    }
    // `unit` is pixels per 720-stage unit.
    inline void ClassicBacking(ImDrawList* list, ImVec2 min, ImVec2 max, ImU32 color, float unit) {
        const float out = kClassicOutset * unit, ramp = kClassicRamp * unit;
        const auto xs = ClassicRampStops(min.x - out, max.x + out, ramp), ys = ClassicRampStops(min.y - out, max.y + out, ramp);
        constexpr int n = static_cast<int>(std::tuple_size_v<decltype(ClassicRamp::at)>);
        const float alpha = static_cast<float>(color >> IM_COL32_A_SHIFT);
        const ImU32 rgb = color & ~IM_COL32_A_MASK;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        list->PrimReserve((n - 1) * (n - 1) * 6, n * n);
        const unsigned base = list->_VtxCurrentIdx;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                list->PrimWriteVtx({xs.at[i], ys.at[j]}, uv, rgb | static_cast<ImU32>(alpha * xs.weight[i] * ys.weight[j] + 0.5F) << IM_COL32_A_SHIFT);
        for (int j = 0; j + 1 < n; ++j)
            for (int i = 0; i + 1 < n; ++i) {
                const unsigned a = base + j * n + i, c = a + n;
                for (const unsigned k : {a, a + 1, c + 1, a, c + 1, c}) list->PrimWriteIdx(static_cast<ImDrawIdx>(k));
            }
    }

    constexpr bool UsesFo4HintBar(Family family) { return family == Family::Fallout4; }
}
