#pragma once
#include "styles/Controls.h"
#include "fusionui/UiColors.h"
#include "styles/HudDraw.h"
#include "core/FrameBacking.h"
#include "fusionui/fo76/Theme.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace fusionui::styles::frames {
    using namespace hudDraw;
    using modern::theme::Family;
    inline bool ClassicFrame() {
        const auto family = modern::theme::CurrentAppearance().family;
        return family == Family::Fallout3 || family == Family::NewVegas;
    }
    inline void Diamond(float x, float y, float radius, ImU32 ink) {
        kit::Canvas()->AddQuad(At(x, y - radius), At(x + radius, y), At(x, y + radius), At(x - radius, y), ink, Px(1));
    }

    // FO4's shaded background (core::framebacking::Fo4Shade) of `ink`; nothing in the other families.
    inline void Fo4Shaded(float x, float y, float width, float height, ImU32 ink) {
        if (modern::theme::CurrentAppearance().family == Family::Fallout4) Box(x, y, width, height, modern::theme::SchemeFill(core::framebacking::Fo4Shade(ink)));
    }

    // FO3 / FNV menus sit on Interface\Shared\Background\solid_black.dds stretched past their brackets: a dark backing whose
    // alpha ramps to nothing outside them, so it has no edge. `color` covers the box and fades out over `feather` beyond it.
    inline void SoftBacking(float x, float y, float width, float height, float feather, ImU32 color) {
        // A backing casts no halo: haloed, a box drawn inside Shadowed came out far darker than the same box in a menu.
        if (CurrentHaloPass() == HaloPass::Halo) return;
        Box(x, y, width, height, color);
        auto* list = kit::Canvas();
        const ImU32 clear = color & ~IM_COL32_A_MASK;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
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

    // FO4's bShowBrackets frame (BSUIComponent), as its boxed HUD widgets and button-hint bar draw it: 2-wide sides with
    // 2-wide ticks 6 long turning in at the top and bottom.
    inline void Fo4Brackets(float x0, float y0, float x1, float y1, ImU32 ink) {
        for (const float edge : {x0, x1}) {
            const float tick = edge == x0 ? 6.0F : -6.0F;
            Line(edge, y0, edge, y1, ink, 2);
            Line(edge, y0, edge + tick, y0, ink, 2);
            Line(edge, y1, edge + tick, y1, ink, 2);
        }
    }

    // Panel's backing colour. `fo4Shade`: the vanilla clip has the shaded background behind this panel (FO4 only).
    inline ImU32 PanelFill(ImU32 ink, bool fo4Shade = false) {
        const auto family = modern::theme::CurrentAppearance().family;
        const float alpha = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
        if (family == Family::Fallout76) return Fade(modern::theme::Backdrop(fo76::theme::MenuPanel), alpha);
        const bool skyrim = family == Family::Skyrim, classic = ClassicFrame();
        // FO3 / FNV: a neutral dark grey whatever the HUD colour, as dark as measured under a vanilla dialogue list.
        const int glassAlpha = family == Family::Starfield ? 225 : skyrim ? 190 : classic ? 170 : 115;
        const bool picked = uicolors::Picked(uicolors::Role::Background) != 0;
        const int fillAlpha = picked ? glassAlpha : core::framebacking::PanelFillAlpha(family, glassAlpha);
        if (fillAlpha == 0) return fo4Shade ? modern::theme::SchemeFill(core::framebacking::Fo4Shade(ink)) : 0;
        const auto glass = family == Family::Starfield ? IM_COL32(16, 27, 39, fillAlpha) : classic ? IM_COL32(13, 13, 13, fillAlpha) : IM_COL32(0, 0, 0, fillAlpha);
        return Fade(modern::theme::Backdrop(glass), alpha);
    }

    // Panel's backing alone, without its frame.
    inline void PanelBacking(float x, float y, float width, float height, ImU32 ink, bool fo4Shade = false) {
        // A backing casts no halo: haloed, a box drawn inside Shadowed came out far darker than the same box in a menu.
        if (CurrentHaloPass() == HaloPass::Halo) return;
        const auto backing = PanelFill(ink, fo4Shade);
        if (ClassicFrame()) core::framebacking::ClassicBacking(kit::Canvas(), At(x, y), At(x + width, y + height), backing, Px(1));
        else Box(x, y, width, height, backing);
    }

    inline void Panel(float x, float y, float width, float height, ImU32 ink, bool fo4Shade = false) {
        PanelBacking(x, y, width, height, ink, fo4Shade);
        const auto family = modern::theme::CurrentAppearance().family;
        if (family == Family::Fallout76) {
            const float alpha = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), Fade(fo76::theme::WindowBorder, alpha), 0, 0, Px(fo76::theme::kWindowBorderWidth / 1.5F));
        } else if (family == Family::Starfield) {
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), Fade(ink, 0.65F), 0, 0, Px(1));
            Box(x, y, 3, height, ink);
        } else if (family == Family::Skyrim) {
            for (const float inset : {0.0F, 3.0F}) {
                Line(x + 8, y + inset, x + width - 8, y + inset, Fade(ink, 0.6F));
                Line(x + 8, y + height - inset, x + width - 8, y + height - inset, Fade(ink, 0.6F));
            }
            Diamond(x, y + height / 2, 4, ink);
            Diamond(x + width, y + height / 2, 4, ink);
        } else if (ClassicFrame()) {
            for (const float side : {x, x + width}) {
                const float inner = side == x ? side + 8 : side - 8;
                Line(side, y, side, y + height, ink, 2);
                Line(side, y, inner, y, ink);
                Line(side, y + height, inner, y + height, ink);
            }
        } else {
            Fo4Brackets(x, y, x + width, y + height, ink);
        }
    }

    // Capitals in Starfield and the fo76 style.
    inline std::string Caption(std::string text) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (family == Family::Starfield || family == Family::Fallout76)
            for (auto& c : text)  // ASCII only: std::toupper follows a C locale another plugin may set to a code page
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        return text;
    }

    inline constexpr float kScreenBoxTop = 60;
    // A menu's main box with its title in the style's one title spec; returns the content top. `fo4Shade`: as for Panel.
    //   FO3 / FNV: the title set into the top line (LUM_HeadlineRect), 26 bold at x + 52 with its capitals centred on the
    //     line, 2-wide sides and a full 2-wide bottom line (bottom_bracket.xml); content from top + 26.
    //   Others: Panel with the title inside at its top-left, x + 24, 24 bold, capitals centred on top + 27, fitted to
    //     width - 48; content from top + 52. Starfield and the fo76 style in capitals (Caption), the fo76 style in its gold.
    inline float TitledPanel(float x, float top, float width, float height, std::string_view title, ImU32 ink, bool fo4Shade = false) {
        const auto caption = Caption(std::string(title));
        if (!ClassicFrame()) {
            Panel(x, top, width, height, ink, fo4Shade);
            const bool gold = modern::theme::CurrentAppearance().family == Family::Fallout76;
            const auto titleInk = gold ? Fade(fo76::theme::Hud(fo76::theme::Gold), static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255) : ink;
            Text(x + 24, TextTop(top + 2, 50, 24), 24, caption, titleInk, Align::Left, true, width - 48);
            return top + 52;
        }
        PanelBacking(x, top, width, height, ink, fo4Shade);
        const float titleX = x + 52, titleWidth = std::min(TextWidth(26, caption), width - 100);
        for (const float side : {x, x + width}) Line(side, top, side, top + height, ink, 2);
        Line(x - 1, top, titleX - 14, top, ink, 2);
        Line(titleX + titleWidth + 14, top, x + width + 1, top, ink, 2);
        Line(x - 1, top + height, x + width + 1, top + height, ink, 2);
        Text(titleX, TextTop(top, 0, 26), 26, caption, ink, Align::Left, true, width - 100);
        return top + 26;
    }

    // A full-screen menu's name on the fo76 style's bottom-left gold plate (CornerPlate, kTradeCorner: on the hint bar's row); nothing
    // in the other families. The plate is measured on the 1080-line stage: on a shorter stage it draws there and shrinks
    // onto this one.
    inline void MenuPlate(std::string_view label) {
        if (modern::theme::CurrentAppearance().family != Family::Fallout76) return;
        const auto stage = kit::CurrentStage();
        const float shrink = stage.h / kit::kFo76Stage.h;
        if (shrink == 1.0F) return fo76::CornerPlate(label, fo76::kTradeCorner);
        auto* list = kit::Canvas();
        const int first = list->VtxBuffer.Size;
        // Drawn past the window before it shrinks: without the wider clip, ImGui culls the label's glyphs.
        list->PushClipRect(kit::Stage(0, 0), kit::Stage(stage.w / shrink, stage.h / shrink));
        fo76::CornerPlate(label, fo76::kTradeCorner);
        list->PopClipRect();
        const ImVec2 origin = kit::Stage(0, 0);
        for (int i = first; i < list->VtxBuffer.Size; ++i) {
            auto& pos = list->VtxBuffer[i].pos;
            pos = {origin.x + (pos.x - origin.x) * shrink, origin.y + (pos.y - origin.y) * shrink};
        }
    }

    // A selected row's highlight in the current family; draw its text in OnHighlight(ink). A faded ink (a hover, a dim
    // row) fades the highlight.
    inline void Highlight(controls::Rect box, ImU32 ink) {
        ink = uicolors::HighlightInk(ink);
        const auto family = modern::theme::CurrentAppearance().family;
        if (family == Family::Fallout4) Box(box.x, box.y, box.width, box.height, ink);
        else if (family == Family::Fallout76) {
            const float s = Scale(), a = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255;
            const float x0 = box.x * s, y0 = box.y * s, x1 = (box.x + box.width) * s, y1 = (box.y + box.height) * s;
            if (a >= 1.0F) fo76::SelectionPlate(x0, y0, x1, y1, 0.65F);
            else fo76::RadialRect(x0, y0, x1, y1, Fade(fo76::theme::Hud(fo76::theme::GoldLight), a), Fade(fo76::theme::Hud(fo76::theme::Gold), a));
        } else if (ClassicFrame()) {
            Box(box.x, box.y, box.width, box.height, Fade(ink, 40.0F / 255));
            kit::Canvas()->AddRect(At(box.x, box.y), At(box.x + box.width, box.y + box.height), ink, 0, 0, Px(1));
        } else if (family == Family::Skyrim) {
            Line(box.x + 6, box.y, box.x + box.width - 6, box.y, Fade(ink, 0.6F));
            Line(box.x + 6, box.y + box.height, box.x + box.width - 6, box.y + box.height, Fade(ink, 0.6F));
            Diamond(box.x, box.y + box.height / 2, 3, ink);
            Diamond(box.x + box.width, box.y + box.height / 2, 3, ink);
        } else {
            Box(box.x, box.y, box.width, box.height, Fade(ink, 0.18F));
            Box(box.x, box.y, 2, box.height, ink);
        }
    }

    // Ink for text on a Highlight: FO4 fills it solid in the ink, so its text turns black; the fo76 style's gold plate takes
    // dark text-on-gold. Other families keep the ink.
    inline ImU32 OnHighlight(ImU32 ink) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (family != Family::Fallout4 && family != Family::Fallout76) return ink;
        const ImU32 dark = family == Family::Fallout4 ? IM_COL32_BLACK : fo76::theme::DarkOnGold;
        return family == Family::Fallout4 && uicolors::HighlightInk(ink) == ink ? dark : uicolors::OnHighlight(dark);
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
