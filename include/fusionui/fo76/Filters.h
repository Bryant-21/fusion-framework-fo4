#pragma once
// Flash-style filters for every fo76 screen (HUD, menus, C.A.M.P.): angle in degrees (45 = down-right),
// distance and blur in stage units, strength as Flash's multiplier. Draw the shadow layers first, then the element
// itself.
#include "fusionui/fo4/Style.h"

#include <algorithm>
#include <cmath>

namespace fusionui::fo76 {
    struct DropShadow {
        ImU32 color = IM_COL32(0, 0, 0, 255);
        float angle = 45.0F;
        float distance = 2.0F;
        float blur = 2.0F;  // 0 = hard copy
        float strength = 1.0F;
    };

    // Every HUD text and icon's shadow. The strength makes up for ShadowLayers' few taps: near black at the glyph's
    // edge, gone 2.5 units out.
    inline constexpr DropShadow kShadow{IM_COL32(0, 0, 0, 255), 45.0F, 2.0F, 2.0F, 1.75F};

    // Calls draw(offset in screen px, tint) once per shadow tap. A blurred shadow is approximated by a core
    // at the offset plus one 8-tap ring per stage unit out to blur/2 (Flash's 3-pass box blur spreads
    // ~blur/2 each side), outer rings fainter. Tuned on blur-2 text: ~0.55 dark 1 px under the glyph edge,
    // background again 3 px out.
    template <class Draw>
    void ShadowLayers(const DropShadow& shadow, float alpha, Draw&& draw) {
        constexpr float kPi = 3.14159265F;
        const float rad = shadow.angle * kPi / 180.0F;
        const ImVec2 base{fo4::Px(shadow.distance * std::cos(rad)), fo4::Px(shadow.distance * std::sin(rad))};
        const auto tint = [&](float weight) {
            const float a = static_cast<float>((shadow.color >> IM_COL32_A_SHIFT) & 0xFF) * alpha * weight * shadow.strength;
            return (shadow.color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(std::fmin(a, 255.0F) + 0.5F) << IM_COL32_A_SHIFT);
        };
        if (shadow.blur <= 0.0F) {
            draw(base, tint(1.0F));
            return;
        }
        draw(base, tint(0.4F));
        const int rings = std::max(1, static_cast<int>(shadow.blur / 2.0F + 0.5F));
        for (int ring = 1; ring <= rings; ++ring) {
            const float r = fo4::Px(static_cast<float>(ring));
            const float weight = 0.05F * static_cast<float>(rings - ring + 1) / static_cast<float>(rings);
            for (int t = 0; t < 8; ++t) {
                const float a = kPi * (static_cast<float>(t) + (ring % 2 == 0 ? 0.5F : 0.0F)) / 4.0F;  // stagger rings
                draw({base.x + r * std::cos(a), base.y + r * std::sin(a)}, tint(weight));
            }
        }
    }
}
