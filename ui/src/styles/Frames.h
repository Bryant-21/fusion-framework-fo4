#pragma once
#include "styles/HudDraw.h"
#include "core/FrameBacking.h"
#include "fusionui/fo76/Theme.h"

namespace fusionui::styles::frames {
    using namespace hudDraw;
    using modern::theme::Family;
    inline bool ClassicFrame() {
        const auto family = modern::theme::CurrentAppearance().family;
        return family == Family::Fallout3 || family == Family::NewVegas;
    }
    // How far a classic panel's backing fades out inside its brackets: the visible part of solid_black.dds's alpha ramp.
    inline constexpr float kClassicFeather = 16;

    inline void Diamond(float x, float y, float radius, ImU32 ink) {
        kit::Canvas()->AddQuad(At(x, y - radius), At(x + radius, y), At(x, y + radius), At(x - radius, y), ink, Px(1));
    }

    // FO4's shaded background (core::framebacking::Fo4Shade) of `ink`; nothing in the other families.
    inline void Fo4Shaded(float x, float y, float width, float height, ImU32 ink) {
        if (modern::theme::CurrentAppearance().family == Family::Fallout4) Box(x, y, width, height, core::framebacking::Fo4Shade(ink));
    }

    // FO3 / FNV menus sit on Interface\Shared\Background\solid_black.dds stretched past their brackets: a dark backing whose
    // alpha ramps to nothing outside them, so it has no edge. `color` covers the box and fades out over `feather` beyond it.
    inline void SoftBacking(float x, float y, float width, float height, float feather, ImU32 color) {
        Box(x, y, width, height, color);
        auto* list = kit::Canvas();
        const ImU32 clear = color & ~IM_COL32_A_MASK;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        // Each edge strip and corner fans out from the box's edge, solid there and clear at the outer rim.
        const auto fan = [&](ImVec2 p0, ImVec2 p1, ImVec2 p2, ImVec2 p3, bool corner) {
            list->PrimReserve(6, 4);
            const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            list->PrimWriteVtx(At(p0.x, p0.y), uv, color);
            list->PrimWriteVtx(At(p1.x, p1.y), uv, corner ? clear : color);
            list->PrimWriteVtx(At(p2.x, p2.y), uv, clear);
            list->PrimWriteVtx(At(p3.x, p3.y), uv, clear);
            for (const int j : {0, 1, 2, 0, 2, 3}) list->PrimWriteIdx(static_cast<ImDrawIdx>(base + j));
        };
        const float l = x - feather, t = y - feather, r = x + width, b = y + height, rr = r + feather, bb = b + feather;
        fan({x, y}, {r, y}, {r, t}, {x, t}, false);
        fan({r, y}, {r, b}, {rr, b}, {rr, y}, false);
        fan({r, b}, {x, b}, {x, bb}, {r, bb}, false);
        fan({x, b}, {x, y}, {l, y}, {l, b}, false);
        fan({x, y}, {x, t}, {l, t}, {l, y}, true);
        fan({r, y}, {rr, y}, {rr, t}, {r, t}, true);
        fan({r, b}, {r, bb}, {rr, bb}, {rr, b}, true);
        fan({x, b}, {l, b}, {l, bb}, {x, bb}, true);
    }

    // `fo4Shade`: the vanilla clip has the shaded background behind this panel (FO4 only).
    inline void Panel(float x, float y, float width, float height, ImU32 ink, bool fo4Shade = false) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (family == Family::Fallout76) {
            const float alpha = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
            Box(x, y, width, height, Fade(modern::theme::Backdrop(fo76::theme::MenuPanel), alpha));
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), Fade(fo76::theme::WindowBorder, alpha), 0, 0, Px(fo76::theme::kWindowBorderWidth / 1.5F));
            return;
        }
        const bool skyrim = family == Family::Skyrim, classic = ClassicFrame();
        // FO3 / FNV: a neutral dark grey whatever the HUD colour, as dark as measured under a vanilla dialogue list.
        const int glassAlpha = family == Family::Starfield ? 225 : skyrim ? 190 : classic ? 170 : 115;
        const int fillAlpha = core::framebacking::PanelFillAlpha(family, glassAlpha);
        if (fo4Shade) Fo4Shaded(x, y, width, height, ink);
        const auto glass = family == Family::Starfield ? IM_COL32(16, 27, 39, fillAlpha) : classic ? IM_COL32(13, 13, 13, fillAlpha) : IM_COL32(0, 0, 0, fillAlpha);
        const auto backing = Fade(modern::theme::Backdrop(glass), static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255);
        if (fillAlpha > 0 && classic) {
            // Fades out inward to clear at the brackets: a backing spilling past them read as a smeared shadow on the HUD.
            const float feather = std::min({kClassicFeather, width / 2, height / 2});
            SoftBacking(x + feather, y + feather, width - 2 * feather, height - 2 * feather, feather, backing);
        } else if (fillAlpha > 0) Box(x, y, width, height, backing);
        if (modern::theme::CurrentAppearance().family == Family::Starfield) {
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), Fade(ink, 0.65F), 0, 0, Px(1));
            Box(x, y, 3, height, ink);
        } else if (skyrim) {
            for (const float inset : {0.0F, 3.0F}) {
                Line(x + 8, y + inset, x + width - 8, y + inset, Fade(ink, 0.6F));
                Line(x + 8, y + height - inset, x + width - 8, y + height - inset, Fade(ink, 0.6F));
            }
            Diamond(x, y + height / 2, 4, ink);
            Diamond(x + width, y + height / 2, 4, ink);
        } else {
            const float cap = ClassicFrame() ? 8.0F : 5.0F;
            for (const float side : {x, x + width}) {
                const float inner = side == x ? side + cap : side - cap;
                Line(side, y, side, y + height, ink, ClassicFrame() ? 2.0F : 1.0F);
                Line(side, y, inner, y, ink);
                Line(side, y + height, inner, y + height, ink);
            }
        }
    }

    inline void Bar(float x, float y, float width, float height, float fill, ImU32 ink) {
        fill = std::clamp(fill, 0.0F, 1.0F);
        if (ClassicFrame()) {
            for (float offset = 0; offset < width; offset += 6.4F)
                Box(x + offset, y, std::min(4.8F, width - offset), height, Fade(ink, offset < width * fill ? 1.0F : 0.18F));
        } else if (modern::theme::CurrentAppearance().family == Family::Skyrim) {
            Line(x, y - 2, x + width, y - 2, ink);
            Line(x, y + height + 2, x + width, y + height + 2, ink);
            Diamond(x - 4, y + height / 2, 4, ink);
            Diamond(x + width + 4, y + height / 2, 4, ink);
            Meter(x, y, width, height, fill, ink);
        } else {
            Meter(x, y, width, height, fill, ink);
        }
    }

}
