#pragma once
#include "styles/fo76/Wheel.h"
#include "styles/fo76/HudDraw.h"
#include "core/IconRuns.h"

namespace fusionui::fo76::wheel::art {
    using namespace hud::draw;
    // The 1920 x 1080 stage.
    inline constexpr float kCx = 959.65F, kCy = 538.75F;            // wheel disk centre
    inline constexpr float kDiskR = 250.5F;                         // #242A2B at 80 % under a #182A40 radial gradient
    inline constexpr float kDiscX = 960.0F, kDiscY = 539.3F, kDiscR = 146.4F;  // centre disc
    inline constexpr float kWedgeIn = 151.5F, kWedgeOut = 248.7F;   // wedge radii, entry 2 at 0 degrees
    inline constexpr float kHalfIn = 0.2478F, kHalfOut = 0.2566F;   // 14.2 / 14.7 degrees: straight sides
    inline constexpr float kOutline = 3.5F;                         // selection outline
    inline constexpr float kIconR = 199.5F, kIconBox = 50.0F;       // the art measures ~50 across
    inline constexpr float kHotkeyR = 276.4F, kHotkeyCap = 15.6F;   // hotkey label, bold 22
    inline constexpr float kListDim = 177.0F / 256.0F;              // wheel layers at 177 / 256 while the list is open
    inline constexpr ImU32 kBacker = IM_COL32(0x18, 0x1C, 0x1D, 0xFF), kGradient = IM_COL32(0x18, 0x2A, 0x40, 0xFF);
    inline ImU32 Backer() { return modern::theme::SchemeFill(kBacker); }
    inline ImU32 Gradient() { return modern::theme::SchemeFill(kGradient); }
    inline constexpr ImU32 kHighlight = IM_COL32(0xF0, 0xC6, 0x58, 0xFF);

    inline ImU32 Alpha(ImU32 color, float alpha) { return Fade(color, alpha); }
    inline ImU32 Scale(ImU32 color, float k) {
        const auto ch = [&](int shift) { return static_cast<ImU32>(static_cast<float>((color >> shift) & 0xFF) * k + 0.5F) << shift; };
        return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (color & IM_COL32_A_MASK);
    }
    inline ImVec2 Polar(float r, float a) { return fo4::Stage(kCx + r * std::cos(a), kCy + r * std::sin(a)); }

    // Colours run from the inner to the outer arc.
    inline void Wedge(float theta, float r0, float r1, float half0, float half1, ImU32 inner, ImU32 outer) {
        const int kSteps = std::max(12, static_cast<int>(half1 * 46));
        auto* list = fo4::Canvas();
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        list->PrimReserve(kSteps * 6, (kSteps + 1) * 2);
        const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        for (int k = 0; k <= kSteps; ++k) {
            const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
            list->PrimWriteVtx(Polar(r0, theta + t * half0), uv, inner);
            list->PrimWriteVtx(Polar(r1, theta + t * half1), uv, outer);
        }
        for (int k = 0; k < kSteps; ++k) {
            const auto i = static_cast<ImDrawIdx>(base + 2 * k);
            list->PrimWriteIdx(i);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 1));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 3));
            list->PrimWriteIdx(i);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 3));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 2));
        }
    }

    inline void Outline(float theta, ImU32 color, float thickness = kOutline, float innerHalf = kHalfIn, float outerHalf = kHalfOut) {
        const int kSteps = std::clamp(static_cast<int>(outerHalf * 62), 16, 96);
        const float r0 = kWedgeIn + thickness / 2, r1 = kWedgeOut - thickness / 2;
        const float h0 = innerHalf - thickness / 2 / r0, h1 = outerHalf - thickness / 2 / r1;
        ImVec2 points[194];
        for (int k = 0; k <= kSteps; ++k) {
            const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
            points[k] = Polar(r0, theta + t * h0);
            points[2 * kSteps + 1 - k] = Polar(r1, theta + t * h1);
        }
        fo4::Canvas()->AddPolyline(points, 2 * (kSteps + 1), color, ImDrawFlags_Closed, fo4::Px(thickness));
    }

    inline void RadialFill(float cx, float cy, float r, ImU32 center, ImU32 rim) {
        constexpr int kSteps = 96;
        auto* list = fo4::Canvas();
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        list->PrimReserve(kSteps * 3, kSteps + 1);
        const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        list->PrimWriteVtx(fo4::Stage(cx, cy), uv, center);
        for (int k = 0; k < kSteps; ++k) {
            const float a = 6.2831853F * static_cast<float>(k) / kSteps;
            list->PrimWriteVtx(fo4::Stage(cx + r * std::cos(a), cy + r * std::sin(a)), uv, rim);
        }
        for (int k = 0; k < kSteps; ++k) {
            list->PrimWriteIdx(base);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + k));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (k + 1) % kSteps));
        }
    }

    // x, y: its top left.
    inline void HandMark(float x, float y, float size, ImU32 ink) {
        fo4::Canvas()->AddRect(fo4::Stage(x, y), fo4::Stage(x + size, y + size), ink, 0.0F, 0, fo4::Px(size * 0.12F));
        const ImVec2 l[] = {fo4::Stage(x + size * 0.36F, y + size * 0.2F), fo4::Stage(x + size * 0.36F, y + size * 0.78F),
                            fo4::Stage(x + size * 0.74F, y + size * 0.78F)};
        fo4::Canvas()->AddPolyline(l, 3, ink, ImDrawFlags_None, fo4::Px(size * 0.16F));
    }

    inline void ItemArt(const Slot& slot, float cx, float cy, float box, ImU32 tint, ImU32 glowColor, float glow, float alpha) {
        const auto art = [&](float dx, float dy, ImU32 color, float a) {
            if (!slot.runs.empty()) core::iconruns::DrawRuns(fo4::Canvas(), slot.runs, cx + dx, cy + dy, box, Fade(color, a), fo4::Stage);
            else Icon(slot.icon.empty() ? "item.type.misc" : slot.icon, cx + dx, cy + dy, box, color, a);
        };
        if (glow > 0.0F) {
            const DropShadow halo{glowColor, 0.0F, 0.0F, 4.0F, glow};
            const float px = fo4::Px(1.0F);
            ShadowLayers(halo, alpha, [&](ImVec2 offset, ImU32 color) {
                art(offset.x / px, offset.y / px, color | IM_COL32_A_MASK, static_cast<float>(color >> IM_COL32_A_SHIFT) / 255.0F);
            });
        }
        art(0, 0, tint, alpha);
    }

    // The "hot" ring roll-on: entries 179 -> 256.
    inline float RingAlpha(float openAge) {
        static constexpr float kHot[] = {179, 194, 210, 225, 241, 256};
        const auto frame = std::min<std::size_t>(static_cast<std::size_t>(std::max(openAge, 0.0F) * 30.0F), 5);
        return kHot[frame] / 256.0F;
    }

    inline void Highlight(float theta, float h0, float h1, ImU32 accent, float alpha) {
        if (alpha <= 0) return;
        const float fill = 84.F / 256.F * alpha;
        const auto gold = theme::Hud(kHighlight);
        Wedge(theta, kWedgeIn, kWedgeOut, h0, h1, Alpha(gold, 196.F / 255.F * fill), Alpha(gold, 68.F / 255.F * fill));
        Outline(theta, Alpha(accent, alpha), kOutline, h0, h1);
    }

    inline void FavoriteSlot(const Slot& slot, float theta, bool selected, float age, const wheel::Palette& p, float alpha,
                             float halfIn, float halfOut, float iconBox) {
        namespace cw = core::wheel;
        if (slot.name.empty()) {
            // The 10 px black frame at 128 / 256 under the backer at 192 / 256.
            Outline(theta, Alpha(IM_COL32(16, 16, 16, 255), 0.5F * alpha), 10.0F, halfIn, halfOut);
            Wedge(theta, kWedgeIn, kWedgeOut, halfIn, halfOut, Alpha(Backer(), 0.75F * alpha), Alpha(Backer(), 0.75F * alpha));
        } else {
            Wedge(theta, kWedgeIn, kWedgeOut, halfIn, halfOut, Alpha(Backer(), alpha), Alpha(Backer(), alpha));
        }
        Highlight(theta, halfIn, halfOut, p.accent, cw::HighlightAlpha(selected, age) * alpha);
        const float ix = kCx + kIconR * std::cos(theta), iy = kCy + kIconR * std::sin(theta);
        if (!slot.name.empty()) {
            const auto pose = cw::IconPoseAt(selected, age);
            ItemArt(slot, ix, iy, iconBox, Scale(slot.tint ? slot.tint : p.ink, pose.brightness), p.accent, pose.glow, alpha);
            if (slot.leftHand) HandMark(ix + 22, iy - 36, 18, Alpha(p.ink, alpha));
        }
    }

    inline void CenterArt(const Slot& slot, const wheel::Palette& p, float alpha) {
        // The art measures ~115 across.
        ItemArt(slot, 959.8F, 540.9F, slot.runs.empty() ? 92.0F : 118.0F, slot.tint ? slot.tint : p.ink, p.accent, 0.0F, alpha);
    }

    inline void Disk(float alpha) {
        // The whole screen under black at 0.3.
        fo4::Canvas()->AddRectFilled({0.0F, 0.0F}, ImGui::GetIO().DisplaySize, Alpha(IM_COL32(0, 0, 0, 255), 0.3F * alpha));
        fo4::hud::Anchor(fo4::hud::Edge::Center);
        fo4::Canvas()->AddCircleFilled(fo4::Stage(kCx, kCy), fo4::Px(kDiskR), Alpha(modern::theme::SchemeFill(IM_COL32(0x24, 0x2A, 0x2B, 204)), alpha), 128);
        RadialFill(kCx, kCy, kDiskR, Alpha(Gradient(), 127.0F / 255.0F * alpha), Alpha(Gradient(), 25.0F / 255.0F * alpha));
    }
}
