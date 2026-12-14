#pragma once
// The fo76 style's menu look, shared by the trade, container, inspect and Pip-Boy screens: the palette (at the
// default HUD colour), the gold selection plate, the button-hint bar and the quantity and confirm modals.
// Coordinates are on a 1920 x 1080 stage; draw inside fo4::BeginMenu(id, dim, kFo76Stage).
#include "fusionui/fo76/Filters.h"
#include "fusionui/fo76/Stage.h"
#include "core/InventoryRows.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::fo76 {
    namespace theme {
        // The coloured entries below (Ink, Gold, GoldLight, PlateLight) are the values at the default HUD
        // colour; menus draw them through Hud(), which follows the player's HUD colour. Dark ink, greys, fills
        // and the rarity / difference colours stay fixed.
        inline constexpr ImU32 kFo76DefaultHud = IM_COL32(255, 219, 119, 255);
        inline constexpr ImU32 Ink = IM_COL32(0xFF, 0xFF, 0xCB, 0xFF);         // body text
        inline constexpr ImU32 Gold = IM_COL32(0xF5, 0xCB, 0x5B, 0xFF);        // headers; selection edge
        inline constexpr ImU32 DarkOnGold = IM_COL32(0x18, 0x1C, 0x1D, 0xFF);  // text on a gold plate
        inline constexpr ImU32 Unavailable = IM_COL32(0x56, 0x61, 0x67, 0xFF);
        inline constexpr ImU32 GoldLight = IM_COL32(0xF9, 0xE1, 0x8C, 0xFF);   // selection centre
        inline constexpr ImU32 PlateLight = IM_COL32(0xFF, 0xFE, 0xC9, 0xFF);  // corner plate gradient start
        // Near-black at 67 %, inside a near-black border 2 px wide at 1080p.
        inline constexpr ImU32 MenuPanel = IM_COL32(3, 3, 3, 170);
        inline constexpr ImU32 WindowBorder = IM_COL32(0, 0, 0, 237);
        inline constexpr float kWindowBorderWidth = 2.0F;
        inline constexpr ImU32 TabBack = MenuPanel;
        inline constexpr ImU32 CardBox = IM_COL32(0x33, 0x33, 0x33, 191);
        inline constexpr ImU32 CardHeader = IM_COL32(0x31, 0x39, 0x3B, 216);
        inline constexpr ImU32 CardRow = IM_COL32(0x07, 0x07, 0x07, 51);
        inline constexpr ImU32 MeterBack = IM_COL32(0x18, 0x1C, 0x1D, 89);
        inline constexpr ImU32 Difference = IM_COL32(0x27, 0xC3, 0xB7, 0xFF);  // inspect difference numbers
        inline constexpr ImU32 Common = IM_COL32(0x89, 0xFF, 0x5B, 0xFF);
        inline constexpr ImU32 Rare = IM_COL32(0x4B, 0xAF, 0xD6, 0xFF);
        inline constexpr ImU32 Epic = IM_COL32(0xA4, 0x3D, 0xFA, 0xFF);
        inline constexpr ImU32 Legendary = IM_COL32(0xE5, 0x97, 0x51, 0xFF);

        // The HUD-colour family: the cream/gold/amber inks (hue 30-70 degrees, not grey). Meaning colours
        // (hostile red, blueprint blue, rarity) and neutral greys are outside it.
        constexpr bool HudFamily(ImU32 c) {
            const int r = (c >> IM_COL32_R_SHIFT) & 0xFF, g = (c >> IM_COL32_G_SHIFT) & 0xFF, b = (c >> IM_COL32_B_SHIFT) & 0xFF;
            const int hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b);
            if (hi == 0 || (hi - lo) * 100 < hi * 15 || r != hi || b != lo) return false;  // grey, or hue outside red..yellow
            return (g - b) * 100 >= (hi - lo) * 50;  // hue >= 30 degrees (60 * (g - b) / (hi - lo))
        }
        struct Hsv {
            float h, s, v;  // h in degrees
        };
        constexpr Hsv ToHsv(ImU32 c) {
            const float r = static_cast<float>((c >> IM_COL32_R_SHIFT) & 0xFF) / 255, g = static_cast<float>((c >> IM_COL32_G_SHIFT) & 0xFF) / 255,
                        b = static_cast<float>((c >> IM_COL32_B_SHIFT) & 0xFF) / 255;
            const float hi = r > g ? (r > b ? r : b) : (g > b ? g : b), lo = r < g ? (r < b ? r : b) : (g < b ? g : b), d = hi - lo;
            float h = 0;
            if (d > 0) h = hi == r ? 60 * ((g - b) / d) : hi == g ? 60 * ((b - r) / d + 2) : 60 * ((r - g) / d + 4);
            if (h < 0) h += 360;
            return {h, hi > 0 ? d / hi : 0, hi};
        }
        struct Rgb {
            float r, g, b;
        };
        constexpr Rgb HsvToRgb(Hsv c) {
            float h = c.h;
            while (h < 0) h += 360;
            while (h >= 360) h -= 360;
            const float s = c.s < 0 ? 0 : c.s > 1 ? 1 : c.s, v = c.v < 0 ? 0 : c.v > 1 ? 1 : c.v;
            const int sector = static_cast<int>(h / 60);
            const float f = h / 60 - static_cast<float>(sector), p = v * (1 - s), q = v * (1 - s * f), t = v * (1 - s * (1 - f));
            switch (sector) {
                case 1: return {q, v, p};
                case 2: return {p, v, t};
                case 3: return {p, q, v};
                case 4: return {t, p, v};
                case 5: return {v, p, q};
                default: return {v, t, p};
            }
        }
        constexpr ImU32 FromHsv(Hsv c, ImU32 alpha) {
            const Rgb rgb = HsvToRgb(c);
            const auto byte = [](float x) { return static_cast<ImU32>(x * 255 + 0.5F); };
            return (byte(rgb.r) << IM_COL32_R_SHIFT) | (byte(rgb.g) << IM_COL32_G_SHIFT) | (byte(rgb.b) << IM_COL32_B_SHIFT) | (alpha & IM_COL32_A_MASK);
        }
        // Relative luminance with a gamma of 2, close enough to sRGB to compare two colours' lightness.
        constexpr float Luma(Rgb c) { return 0.2126F * c.r * c.r + 0.7152F * c.g * c.g + 0.0722F * c.b * c.b; }
        constexpr float Luma(ImU32 c) { return Luma(HsvToRgb(ToHsv(c))); }
        constexpr float Sqrt(float x) {
            float r = x > 1 ? x : 1;
            for (int i = 0; i < 24; ++i) r = (r + x / r) / 2;
            return r;
        }
        // Takes the step (hue, saturation, luminance) that turns `from` into `ink` and applies it to `to`, so `from`
        // itself draws as exactly `to`. Saturation rises toward full as the ink's does, so an already saturated `to`
        // cannot be pushed past it. The hue turn fades out as `to` saturates (the cream->gold turn would make a
        // yellow HUD orange). A grey `to` stays grey. The result keeps `ink`'s alpha.
        constexpr ImU32 InkStep(ImU32 ink, ImU32 from, ImU32 to) {
            const Hsv i = ToHsv(ink), base = ToHsv(from), h = ToHsv(to);
            const float s = h.s <= base.s ? (base.s > 0 ? h.s * i.s / base.s : h.s) : 1 - (1 - h.s) * (1 - i.s) / (1 - base.s);
            const float turn = h.s <= base.s ? 1 : ((1 - h.s) / (1 - base.s)) * ((1 - h.s) / (1 - base.s));
            Hsv out{h.h + (i.h - base.h) * turn, s, h.v};
            const float luma = Luma(HsvToRgb(out)), target = Luma(to) * Luma(ink) / Luma(from);
            if (luma > 0) out.v *= Sqrt(target / luma);
            return FromHsv(out, ink);
        }
        // Everything is the player's HUD colour. A HUD-family ink is cream (Ink) turned by some step. The same step
        // is applied to `hud`. Cream and the default HUD therefore draw as exactly `hud`. Gold, the highlight, draws
        // as a darker `hud` (exactly Gold when `hud` is cream), as much darker as gold is than cream.
        // Any other colour is returned unchanged.
        constexpr ImU32 HudTint(ImU32 fo76, ImU32 hud) {
            if (!HudFamily(fo76)) return fo76;
            if ((fo76 | IM_COL32_A_MASK) == kFo76DefaultHud) return (hud & ~IM_COL32_A_MASK) | (fo76 & IM_COL32_A_MASK);
            return InkStep(fo76, Ink, hud);
        }
        // The highlight inks: the golds of titles and selection plates (every HUD-family ink but cream and the default HUD).
        constexpr bool HighlightInk(ImU32 fo76) {
            const ImU32 opaque = fo76 | IM_COL32_A_MASK;
            return HudFamily(fo76) && opaque != Ink && opaque != kFo76DefaultHud;
        }
        // FusionHUD [General] sColorScheme. Hud: inks follow the HUD colour. Dark: the same inks over dark
        // backers. Fo76: the literal inks over those backers, the HUD colour ignored.
        enum class ColorScheme : std::uint8_t { Hud, Dark, Fo76 };
        // `highlight` (opaque; 0 = automatic) is the player's chosen highlight colour ([General] sHighlightColor): under
        // any scheme it replaces Gold, and the other highlight inks take Gold's step to them from it (GoldLight, the
        // plate's lighter centre).
        constexpr ImU32 SchemeInk(ColorScheme scheme, ImU32 fo76, ImU32 hud, ImU32 highlight = 0) {
            if (highlight != 0 && HighlightInk(fo76)) return InkStep(fo76, Gold, highlight);
            return scheme == ColorScheme::Fo76 ? fo76 : HudTint(fo76, hud);
        }
        constexpr bool DarkBackers(ColorScheme scheme) { return scheme != ColorScheme::Hud; }
        // Backer opacity, the selection plate and the ink on it. Dark and Fallout 76 use `fo76`; HUD Colour keeps its
        // lighter look, `hud`.
        constexpr ImU32 SchemeLook(ColorScheme scheme, ImU32 fo76, ImU32 hud) { return DarkBackers(scheme) ? fo76 : hud; }
        // Loot panel: a #0D1210 body at 114, a #181C1D weight footer layer at 89 over it and a #181C1D hairline.
        inline constexpr ImU32 LootBody = IM_COL32(0x0D, 0x12, 0x10, 114);
        inline constexpr ImU32 LootFooter = IM_COL32(0x18, 0x1C, 0x1D, 89);
        inline constexpr ImU32 LootStroke = IM_COL32(0x18, 0x1C, 0x1D, 255);
        // Process-wide, set by FusionHUD for the Fallout 76 styles; Hud elsewhere. Any thread.
        ColorScheme Scheme();
        void SetScheme(ColorScheme scheme);
        // The chosen highlight colour for SchemeInk, 0 for automatic. Process-wide, set by FusionHUD. Any thread.
        ImU32 Highlight();
        void SetHighlight(ImU32 highlight);
        // SchemeInk with Scheme() and the player's HUD colour (common::HudColor()).
        ImU32 Hud(ImU32 fo76);
        // For screens shared by every style. Returns `fo76` (the literal ink) while drawing the Fallout 76 family
        // under the Fallout 76 scheme, else exactly common::HudColor(). The family check is needed because clients that
        // never set the scheme keep the last one set.
        ImU32 MenuInk(ImU32 fo76 = Ink);
        // The Fallout 76 family drawing under the Fallout 76 scheme: the literal look, which HUD Colour and Dark leave alone.
        bool Fo76Inks();
    }

    inline constexpr DropShadow kTextShadow = kShadow, kIconShadow = kShadow;

    // The y that sets fo4::Text capitals of `size` centred in [top, top + height] (Roboto Condensed: cap top 444 and cap
    // height 1456 of 2048 em units).
    inline float TextTop(float top, float height, float size) { return top + height / 2 - (444.0F + 1456.0F / 2) / 2048.0F * size; }

    // fo4::Text / icons::Draw with a Flash drop shadow under them.
    void ShadowText(float x, float y, float size, std::string_view text, ImU32 color, bool bold = false, float spacing = 0.0F,
                    fo4::Align align = fo4::Align::Left, const DropShadow& shadow = kTextShadow);
    void ShadowIcon(std::string_view key, float cx, float cy, float size, ImU32 tint, const DropShadow& shadow = kIconShadow,
                    float angle = 0.0F);

    // An fo76 style window: theme::MenuPanel at the player's background settings, theme::WindowBorder round it.
    void Window(float x0, float y0, float x1, float y1, float alpha = 1.0F);

    // The gold selection: radial #F9E18C -> #F5CB5B with a gold glow (blur 16) of `glow` strength.
    void SelectionPlate(float x0, float y0, float x1, float y1, float glow = 1.25F);
    // Flash-style radial gradient filling a rectangle: `inner` at the centre, `outer` on the inscribed ellipse.
    void RadialRect(float x0, float y0, float x1, float y1, ImU32 inner, ImU32 outer);

    // A page's corner plate. It is 40.55 tall on the left edge, and its right side slants 54.8 inward toward the
    // bottom. It is filled with a horizontal #FFFEC9 -> #F5CB5B gradient (HUD-tinted) and carries a 26 bold #181C1D
    // label, shrunk to fit its text field. The trade screen adds a dark corner wedge.
    struct CornerPlateLook {
        float left, top, width;  // the plate's top edge
        float gradientX0;        // where the gradient starts (#FFFEC9)
        float textX, textY, textWidth;  // the label's text field
        bool wedge;              // the black wedge: the corner fades to 90 % black
    };
    inline constexpr CornerPlateLook kTradeCorner{-0.25F, 1015.7F, 240.45F, 25.0F, 14.0F, 1018.3F, 182.0F, true};
    void CornerPlate(std::string_view label, const CornerPlateLook& look = kTradeCorner);

    // The button-hint bar: "KEY) LABEL" groups 20 apart on a black 40 % strip (padding 8), without brackets. Text is
    // #FFFFCB and disabled hints are at 50 %. `y` is the bar's registration point (the screens' bottom bar: 1011.5,
    // which styles::controls::ScreenHints draws). A bar in the bottom row shrinks to clear the corner plate. Returns
    // the clicked hint or -1.
    // `ink` and `scale` let the Pip-Boy page draw it in its own colour and units. Labels are bold and keys regular.
    int HintBar(std::span<const fo4::Hint> hints, float y, float centerX = 960.0F, ImU32 ink = theme::Hud(theme::Ink), float scale = 1.0F,
                bool boldLabels = true, bool interactive = true);

    // The condition meter at (x0, y0): 160 x 24 backing at 35 % in a cream outline, a gold bar inset 6 shrinking toward
    // the right end, a cream overcharge line over it above 100 %, a cream slash when broken. `condition` 0..2.
    void ConditionMeter(float x0, float y0, float condition);
    void ConditionMeter(float x0, float y0, float condition, float threshold);
    struct MeterInks { ImU32 back, fill, ink; };
    void ConditionMeter(float x0, float y0, float condition, float scale, const MeterInks& inks);
    void ConditionMeter(float x0, float y0, float condition, float scale, const MeterInks& inks, float threshold);

}
