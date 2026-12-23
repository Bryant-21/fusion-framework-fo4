#include "styles/ConditionLabel.h"
#include "styles/ConditionNumbers.h"
#include "styles/ConditionFill.h"
#include "styles/fo76/InventoryModals.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Common.h"
#include "fusionui/Icons.h"
#include "styles/Controls.h"

#include <imgui_internal.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace fusionui::fo76 {
    namespace {
        std::atomic<theme::ColorScheme>& SchemeStore() {
            static std::atomic<theme::ColorScheme> scheme{theme::ColorScheme::Hud};
            return scheme;
        }
        std::atomic<ImU32>& HighlightStore() {
            static std::atomic<ImU32> highlight{};
            return highlight;
        }
    }
    theme::ColorScheme theme::Scheme() { return SchemeStore().load(std::memory_order_relaxed); }
    void theme::SetScheme(ColorScheme scheme) { SchemeStore().store(scheme, std::memory_order_relaxed); }
    ImU32 theme::Highlight() {
        const ImU32 picked = uicolors::Picked(uicolors::Role::Highlight);
        return picked ? picked : HighlightStore().load(std::memory_order_relaxed);
    }
    void theme::SetHighlight(ImU32 highlight) { HighlightStore().store(highlight, std::memory_order_relaxed); }
    ImU32 theme::Hud(ImU32 fo76) { return SchemeInk(Scheme(), fo76, common::HudColor(), Highlight()); }
    bool theme::Fo76Inks() {
        return Scheme() == ColorScheme::Fo76 && modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout76;
    }
    ImU32 theme::MenuInk(ImU32 fo76) { return Fo76Inks() ? fo76 : common::HudColor(); }

    using fo4::Align;
    using fo4::Canvas;
    using fo4::Px;
    using fo4::Stage;
    using fo4::TextWidth;

    namespace {
        ImU32 WithAlpha(ImU32 color, float alpha) {
            const float a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0F, 1.0F);
            return (color & ~IM_COL32_A_MASK) | static_cast<ImU32>(a + 0.5F) << IM_COL32_A_SHIFT;
        }
        float AlphaOf(ImU32 color) { return static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0F; }

        ImU32 Lerp(ImU32 a, ImU32 b, float t) {
            const auto ch = [&](int shift) {
                const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
                return static_cast<ImU32>(x + (y - x) * t + 0.5F) << shift;
            };
            return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
        }

        void Rect(float x0, float y0, float x1, float y1, ImU32 color) { Canvas()->AddRectFilled(Stage(x0, y0), Stage(x1, y1), color); }

        std::string Upper(std::string_view text) {
            std::string out(text);
            for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        }

        bool MouseMoved() {
            const auto d = ImGui::GetIO().MouseDelta;
            return d.x != 0.0F || d.y != 0.0F;
        }

        // Window box: the menu fades behind an open modal, then the box.
        constexpr float kModalTitleDy = 10.0F;  // the quantity and confirm headers, under their box's top
        void ModalBox(float x0, float y0, float x1, float y1) {
            Canvas()->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 140));
            Window(x0, y0, x1, y1);
        }
    }

    void ShadowText(float x, float y, float size, std::string_view text, ImU32 color, bool bold, float spacing, Align align,
                    const DropShadow& shadow) {
        if (text.empty()) return;
        const float unit = Px(1.0F);
        ShadowLayers(shadow, AlphaOf(color), [&](ImVec2 offset, ImU32 tint) {
            fo4::Text(x + offset.x / unit, y + offset.y / unit, size, text, tint, bold, spacing, align);
        });
        fo4::Text(x, y, size, text, color, bold, spacing, align);
    }

    void ShadowIcon(std::string_view key, float cx, float cy, float size, ImU32 tint, const DropShadow& shadow, float angle) {
        if (key.empty()) return;
        const auto centre = Stage(cx, cy);
        ShadowLayers(shadow, AlphaOf(tint), [&](ImVec2 offset, ImU32 color) {
            icons::Draw(Canvas(), key, {centre.x + offset.x, centre.y + offset.y}, Px(size), color, 1.0F, false, angle);
        });
        icons::Draw(Canvas(), key, centre, Px(size), tint, 1.0F, false, angle);
    }

    void Window(float x0, float y0, float x1, float y1, float alpha) {
        Rect(x0, y0, x1, y1, WithAlpha(modern::theme::Backdrop(theme::MenuPanel), alpha));
        Canvas()->AddRect(Stage(x0, y0), Stage(x1, y1), WithAlpha(theme::WindowBorder, alpha), 0.0F, 0, Px(theme::kWindowBorderWidth));
    }

    void RadialRect(float x0, float y0, float x1, float y1, ImU32 inner, ImU32 outer) {
        // A fan from the centre to points around the rectangle; each rim point takes the gradient colour at
        // its distance on the inscribed ellipse (a radial box), clamped to the outer stop.
        const float cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, rx = (x1 - x0) / 2, ry = (y1 - y0) / 2;
        constexpr int kPerEdge = 6;
        std::vector<ImVec2> rim;
        rim.reserve(4 * kPerEdge);
        const std::array<ImVec2, 5> corners{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, {x0, y0}}};
        for (int e = 0; e < 4; ++e)
            for (int i = 0; i < kPerEdge; ++i) {
                const float t = static_cast<float>(i) / kPerEdge;
                rim.push_back({corners[e].x + (corners[e + 1].x - corners[e].x) * t, corners[e].y + (corners[e + 1].y - corners[e].y) * t});
            }
        auto* list = Canvas();
        const int n = static_cast<int>(rim.size());
        list->PrimReserve(n * 3, n + 1);
        const auto uv = list->_Data->TexUvWhitePixel;
        const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        list->PrimWriteVtx(Stage(cx, cy), uv, inner);
        for (const auto& p : rim) {
            const float d = std::hypot((p.x - cx) / std::max(rx, 0.01F), (p.y - cy) / std::max(ry, 0.01F));
            list->PrimWriteVtx(Stage(p.x, p.y), uv, Lerp(inner, outer, std::min(d, 1.0F)));
        }
        for (int i = 0; i < n; ++i) {
            list->PrimWriteIdx(base);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % n));
        }
    }

    void SelectionPlate(float x0, float y0, float x1, float y1, float glow) {
        if (glow > 0.0F) {
            const DropShadow halo{theme::Hud(theme::Gold), 0.0F, 0.0F, 16.0F, glow};
            const float unit = Px(1.0F);
            ShadowLayers(halo, 1.0F, [&](ImVec2 offset, ImU32 tint) {
                Rect(x0 + offset.x / unit, y0 + offset.y / unit, x1 + offset.x / unit, y1 + offset.y / unit, tint);
            });
        }
        RadialRect(x0, y0, x1, y1, theme::Hud(theme::GoldLight), theme::Hud(theme::Gold));
    }

    void CornerPlate(std::string_view label, const CornerPlateLook& look) {
        if (label.empty()) return;
        auto* list = Canvas();
        if (look.wedge) {
            // A 45 degree triangle off the corner, alpha 0 on the hypotenuse and
            // 229 at (-2.8, 1108.8) on the gradient axis, so 216 at the screen corner.
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            const ImVec2 points[3]{Stage(0.0F, 551.5F), Stage(529.6F, 1081.0F), Stage(0.0F, 1081.0F)};
            const ImU32 colors[3]{IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 216)};
            list->PrimReserve(3, 3);
            const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            for (int i = 0; i < 3; ++i) list->PrimWriteVtx(points[i], uv, colors[i]);
            for (int i = 0; i < 3; ++i) list->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
        }
        constexpr float kHeight = 40.55F, kSlant = 54.8F;
        const float x0 = look.left, x1 = look.left + look.width, y0 = look.top, y1 = look.top + kHeight;
        const ImVec2 plate[4]{Stage(x0, y0), Stage(x1, y0), Stage(x1 - kSlant, y1), Stage(x0, y1)};
        const int first = list->VtxBuffer.Size;
        list->AddConvexPolyFilled(plate, 4, IM_COL32_WHITE);
        ImGui::ShadeVertsLinearColorGradientKeepAlpha(list, first, list->VtxBuffer.Size, Stage(look.gradientX0, y0), Stage(x1, y0),
                                                      theme::Hud(theme::PlateLight), theme::Hud(theme::Gold));
        const auto text = Upper(label);
        const float width = TextWidth(26.0F, text, true);
        const float size = width > look.textWidth - 4.0F ? 26.0F * (look.textWidth - 4.0F) / width : 26.0F;
        fo4::Text(look.textX + 2.0F, look.textY + 1.4F + (26.0F - size) / 2.0F, size, text, uicolors::OnHighlight(theme::DarkOnGold), true);
    }

    namespace {
        // HintBar's row at `scale`: buttons sit 20 apart and the strip is padded by one value (12 px at 1080p) on all four sides.
        constexpr float kHintPad = 12.0F, kHintSpacing = 20.0F, kHintText = 26.0F, kHintKeyGap = 6.0F, kHintGlyph = 13.5F;
        bool DrawsGlyph(const fo4::Hint& hint) {
            return common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD && common::IsPadGlyph(hint.padButton);
        }
        struct HintRow {
            std::vector<std::string> keys, labels;
            std::vector<float> keyWidths, widths;
            float total = 0.0F;  // without the strip's padding
        };
        HintRow MeasureHints(std::span<const fo4::Hint> hints, float scale, bool boldLabels) {
            HintRow row;
            // Measured at the drawn pixel size: a small bar (shrunk to fit, or on a stage scaled up) measured at its stage size
            // came out narrower than it draws and its hints ran together.
            const auto drawnWidth = [&](std::string_view text, bool bold) { return TextWidth(Px(kHintText * scale), text, bold) / Px(1.0F); };
            for (const auto& hint : hints) {
                row.keys.push_back(std::string(hint.key) + ")");
                row.labels.push_back(Upper(hint.label));
                row.keyWidths.push_back(DrawsGlyph(hint) ? common::PadGlyphWidth(Px(kHintGlyph * scale), hint.padButton) / Px(1.0F) : drawnWidth(row.keys.back(), false));
                row.widths.push_back(row.keyWidths.back() + kHintKeyGap * scale + drawnWidth(row.labels.back(), boldLabels));
                row.total += row.widths.back();
            }
            row.total += kHintSpacing * scale * static_cast<float>(hints.size() - 1);
            return row;
        }
    }

    int HintBar(std::span<const fo4::Hint> hints, float y, float centerX, ImU32 baseInk, float scale, bool boldLabels, bool interactive) {
        // The strip starts 5 below the bar's origin.
        const float kOffset = 5.0F * scale, kPad = kHintPad * scale, kSpacing = kHintSpacing * scale;
        const float kKeySize = kHintText * scale, kLabelSize = kHintText * scale, kKeyGap = kHintKeyGap * scale, kGlyph = kHintGlyph * scale;
        const float kHeight = kKeySize + 2 * kPad, kTextDy = 4.0F * scale + (kHeight - 38.0F * scale) / 2;
        constexpr float kPlateClearance = 250.0F;
        if (hints.empty()) return -1;
        const auto [keys, labels, keyWidths, widths, total] = MeasureHints(hints, scale, boldLabels);
        // A row wider than the stage, less 40 units of 1080 each side, draws again evenly smaller (keys, labels, gaps and
        // strip). The 1-unit slack absorbs glyph rounding, so it shrinks once. The screen's bottom bar instead keeps clear
        // of the bottom-left name plate (kTradeCorner, 240 wide).
        const auto stage = fo4::CurrentStage();
        const float margin = (y > 0.85F * stage.h ? kPlateClearance : 40.0F) * stage.h / 1080.0F;
        const float room = 2.0F * (std::min(centerX, stage.w - centerX) - margin);
        if (const float wide = total + 2 * kPad; room > 0.0F && wide > room + 1.0F)
            return HintBar(hints, y, centerX, baseInk, scale * room / wide, boldLabels, interactive);
        const float left = centerX - total / 2, top = y + kOffset;
        Rect(left - kPad, top, left + total + kPad, top + kHeight, modern::theme::SchemeFill(IM_COL32(0, 0, 0, 102)));

        int clicked = -1;
        float x = left;
        for (std::size_t i = 0; i < hints.size(); ++i) {
            const bool enabled = hints[i].enabled;
            const bool hover = enabled && interactive && ImGui::IsMouseHoveringRect(Stage(x, top), Stage(x + widths[i], top + kHeight));
            if (hover) {
                Rect(x - 2.0F * scale, top, x + widths[i] + 2.0F * scale, top + kHeight, theme::Hud(theme::Gold));
                common::ClaimPointer(Stage(x, top), Stage(x + widths[i], top + kHeight));
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = static_cast<int>(i);
            }
            const ImU32 ink = hover ? uicolors::OnHighlight(theme::DarkOnGold) : WithAlpha(baseInk, enabled ? 1.0F : 0.5F);
            // The hint bar has no filter; a drop shadow under a glyph or label read as a second, offset copy.
            if (DrawsGlyph(hints[i])) common::PadGlyph(Canvas(), Stage(x + keyWidths[i] / 2, top + kHeight / 2), Px(kGlyph), hints[i].padButton, ink);
            else fo4::Text(x, top + kTextDy, kKeySize, keys[i], ink);
            fo4::Text(x + keyWidths[i] + kKeyGap, top + kTextDy, kLabelSize, labels[i], ink, boldLabels);
            x += widths[i] + kSpacing;
        }
        return clicked;
    }

    ModalResult Quantity(const QuantityModal& m, core::inventory::Quantity& q, const fo4::Nav& nav, const screens::QuantityTotal& total) {
        // Trade quantity modal: box 700..1220 x 414..708 (1-px gold edge, its hint bar inside), header 28 bold gold, value box 888..1029 x
        // 492..533.5 (32 bold, gold edge), slider track 757..1162 x 551.5..597 in a cream band with arrows outside, thumb 17 x 78.
        // At a workbench instead: box 549.35..1366.35 x 346.1..757.3 (#111414 at 244, its
        // header band to 440.4 solid, a 1-px gold edge, no screen dim), header 32 gold centred at 957.5 from 362.35, value box
        // 886.15..1026.65 x 481..522.5 (32 at 482.95), slider frame 715.3..1199.9 x 545.4..606.5, track 755..1160 x
        // 553..598.9, thumb 16.8 x 78.3 from 536.8.
        const bool bench = m.workbench;
        const float kX0 = 700.0F, kX1 = 1220.0F, kY0 = 414.0F, kY1 = 708.0F;
        const float kTrack0 = bench ? 755.0F : 757.0F, kTrack1 = bench ? 1160.0F : 1162.0F, kTrackY0 = bench ? 553.0F : 551.5F,
                    kTrackY1 = bench ? 598.9F : 597.0F, kThumbW = bench ? 16.8F : 17.0F, kThumbY0 = bench ? 536.8F : 535.3F,
                    kThumbY1 = bench ? 615.1F : 613.6F, cx = bench ? 957.5F : 960.0F;
        // A trade's total goes under the slider, drawn as Confirm draws its price; the box and its hint bar move down for it.
        const bool priced = !bench && !total.value.empty();
        const float grow = priced ? 70.0F : 0.0F;
        ModalResult result;
        if (bench) {
            Rect(549.35F, 346.1F, 1366.35F, 757.3F, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 244)));
            Rect(549.35F, 346.1F, 1366.35F, 440.4F, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 255)));
            Canvas()->AddRect(Stage(549.35F, 346.1F), Stage(1366.35F, 757.3F), theme::Hud(theme::Gold), 0.0F, 0, Px(1.0F));
            ShadowText(cx, 362.35F, 32.0F, Upper(m.header), theme::Hud(theme::Gold), true, 0.0F, Align::Center);
            Rect(886.15F, 481.0F, 1026.65F, 522.5F, IM_COL32(0, 0, 0, 255));
            Canvas()->AddRect(Stage(886.15F, 481.0F), Stage(1026.65F, 522.5F), theme::Hud(IM_COL32(0xDC, 0xB7, 0x52, 0xFF)), 0.0F, 0, Px(1.0F));
            ShadowText(957.95F, 482.95F, 32.0F, std::to_string(q.value), theme::Hud(theme::Ink), true, 0.0F, Align::Center);
        } else {
            Rect(kX0, kY0, kX1, kY1 + grow, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 244)));
            Canvas()->AddRect(Stage(kX0, kY0), Stage(kX1, kY1 + grow), theme::Hud(theme::Gold), 0.0F, 0, Px(1.0F));
            // the quantity title sits 6 lower than the confirm's
            ShadowText(cx, kY0 + kModalTitleDy + 6.0F, 28.0F, Upper(m.header), theme::Hud(theme::Gold), true, 0.0F, Align::Center);
            Rect(888.4F, 492.0F, 1028.9F, 533.5F, IM_COL32(0, 0, 0, 255));
            Canvas()->AddRect(Stage(888.4F, 492.0F), Stage(1028.9F, 533.5F), theme::Hud(IM_COL32(0xDC, 0xB7, 0x52, 0xFF)), 0.0F, 0, Px(1.0F));
            ShadowText(958.6F, 492.5F, 32.0F, std::to_string(q.value), theme::Hud(theme::Ink), true, 0.0F, Align::Center);
        }

        auto* list = Canvas();
        const float mid = (kTrackY0 + kTrackY1) / 2;
        if (bench) {
            list->AddRect(Stage(715.3F, 545.4F), Stage(1199.9F, 606.5F), theme::Hud(theme::Ink), 0.0F, 0, Px(2.0F));
            Rect(kTrack0, kTrackY0, kTrack1, kTrackY1, IM_COL32(0x18, 0x1C, 0x1D, 255));
            // The arrows fill the frame's end caps.
            list->AddTriangleFilled(Stage(715.8F, mid), Stage(753.2F, 546.2F), Stage(753.2F, 605.8F), theme::Hud(theme::Ink));
            list->AddTriangleFilled(Stage(1198.6F, mid), Stage(1161.3F, 546.2F), Stage(1161.3F, 605.8F), theme::Hud(theme::Ink));
        } else {
            Rect(kTrack0, 543.9F, kTrack1, 605.0F, theme::Hud(theme::Ink));
            Rect(kTrack0 + 3.5F, kTrackY0, kTrack1 - 3.5F, kTrackY1, IM_COL32(0x11, 0x14, 0x14, 255));
            list->AddTriangleFilled(Stage(717.6F, mid), Stage(kTrack0 + 0.5F, 543.9F), Stage(kTrack0 + 0.5F, 605.0F), theme::Hud(theme::Ink));
            list->AddTriangleFilled(Stage(1202.2F, mid), Stage(kTrack1 - 0.5F, 543.9F), Stage(kTrack1 - 0.5F, 605.0F), theme::Hud(theme::Ink));
        }
        const float thumbX = kTrack0 + (kTrack1 - kTrack0 - kThumbW) * q.Fraction();
        const DropShadow thumbGlow{theme::CardHeader | IM_COL32_A_MASK, 0.0F, 0.0F, 4.0F, 0.75F};
        const float unit = Px(1.0F);
        ShadowLayers(thumbGlow, 1.0F, [&](ImVec2 o, ImU32 tint) {
            Rect(thumbX + o.x / unit, kThumbY0 + o.y / unit, thumbX + kThumbW + o.x / unit, kThumbY1 + o.y / unit, tint);
        });
        Rect(thumbX, kThumbY0, thumbX + kThumbW, kThumbY1, theme::Hud(theme::Ink));
        if (priced) {
            const float vw = TextWidth(32.0F, total.value, true), x = 960.0F - (26.0F + 6.0F + vw) / 2;
            ShadowIcon(total.currency, x + 13.0F, 647.7F, 26.0F, theme::Hud(theme::Ink));
            ShadowText(x + 32.0F, 626.0F, 32.0F, total.value, theme::Hud(theme::Ink), true);
            if (!total.warning.empty()) ShadowText(960.0F, 666.0F, 22.0F, total.warning, theme::Hud(theme::Ink), false, 0.0F, Align::Center);
        }

        int delta = nav.dx;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) delta += q.Step();
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) delta -= q.Step();
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.0F) delta += wheel > 0.0F ? 1 : -1;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(Stage(kTrack0, 530.0F), Stage(kTrack1, 620.0F))) {
            const float fx = (ImGui::GetIO().MousePos.x - Stage(kTrack0, 0.0F).x) / Px(kTrack1 - kTrack0);
            const int target = 1 + static_cast<int>(std::lround(std::clamp(fx, 0.0F, 1.0F) * static_cast<float>(q.maximum - 1)));
            delta += target - q.value;
        }
        if (delta != 0) result.changed = q.Adjust(delta);

        int clicked = -1, cancelAt = 1;
        bool max = false;
        if (bench) {
            const std::array<fo4::Hint, 2> hints{{{FUSIONUI_PAD_A, fo4::AcceptKeyName(), m.accept}, {FUSIONUI_PAD_B, "TAB", m.cancel}}};
            clicked = styles::controls::ScreenHints(hints, theme::Hud(theme::Ink));
        } else {
            max = m.maxValue > 0;
            std::array<fo4::Hint, 3> hints{{{FUSIONUI_PAD_A, "Space", m.accept}, {FUSIONUI_PAD_LS, "Q", m.max}, {FUSIONUI_PAD_B, "TAB", m.cancel}}};
            if (!max) hints[1] = hints[2];
            cancelAt = max ? 2 : 1;
            clicked = HintBar(std::span(hints.data(), max ? 3U : 2U), 646.0F + grow, cx, theme::Hud(theme::Ink), 1.0F, true);
        }
        if (max && (clicked == 1 || ImGui::IsKeyPressed(ImGuiKey_Q, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadL3, false)))
            result.changed = q.Adjust(std::min(m.maxValue, q.maximum) - q.value) || result.changed;
        if (nav.accept || clicked == 0 || (!bench && ImGui::IsKeyPressed(ImGuiKey_Space, false))) result.choice = 0;
        else if (nav.cancel || clicked == cancelAt) result.choice = 1;
        return result;
    }

    int Confirm(const ConfirmModal& m, int& selected, const fo4::Nav& nav) {
        // Purchase confirm modal: box 714.5..1205.5 x 392..686, header 28 bold gold, item line 28 at
        // 439.8, price 32 bold with its currency icon at 474, button list from 559.5.
        constexpr float kX0 = 714.5F, kX1 = 1205.5F, kY0 = 392.1F, kY1 = 686.2F;
        constexpr float kButtonW = 300.0F, kButtonH = 35.0F, kButtonPitch = 41.5F, kListTop = 559.5F;
        ModalBox(kX0, kY0, kX1, kY1);
        ShadowText(960.0F, kY0 + kModalTitleDy, 28.0F, Upper(m.header), theme::Hud(theme::Gold), true, 0.0F, Align::Center);
        float lineY = 439.8F;
        if (!m.warning.empty()) {
            ShadowText(960.0F, lineY, 22.0F, m.warning, theme::Hud(theme::Ink), false, 0.0F, Align::Center);
            lineY += 30.0F;
        }
        ShadowText(960.0F, lineY, 28.0F, m.item, theme::Hud(theme::Ink), false, 0.0F, Align::Center);
        if (!m.value.empty()) {
            const float vw = TextWidth(32.0F, m.value, true), w = 26.0F + 6.0F + vw;
            const float x = 960.0F - w / 2;
            // The price keeps its place under the item line, which a warning pushes down.
            ShadowIcon(m.currency, x + 13.0F, lineY + 56.2F, 26.0F, theme::Hud(theme::Ink));
            ShadowText(x + 32.0F, lineY + 34.5F, 32.0F, m.value, theme::Hud(theme::Ink), true);
        }

        const int count = static_cast<int>(m.buttons.size());
        const auto usable = [&](int i) { return i != m.disabled; };
        selected = std::clamp(selected, 0, std::max(0, count - 1));
        if (!usable(selected)) selected = (selected + 1) % std::max(count, 1);
        if (nav.dy != 0 && count > 0) {
            int next = selected;
            for (int step = 0; step < count; ++step) {
                next = (next + nav.dy + count) % count;
                if (usable(next)) break;
            }
            selected = next;
        }
        int chosen = nav.accept && usable(selected) ? selected : nav.cancel ? count - 1 : -1;
        for (int i = 0; i < count; ++i) {
            const float x0 = 960.0F - kButtonW / 2, y0 = kListTop + static_cast<float>(i) * kButtonPitch;
            const bool hover = ImGui::IsMouseHoveringRect(Stage(x0, y0), Stage(x0 + kButtonW, y0 + kButtonH));
            if (hover && usable(i)) {
                if (MouseMoved()) selected = i;
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) chosen = i;
            }
            const auto label = Upper(m.buttons[static_cast<std::size_t>(i)]);
            if (i == selected) {
                SelectionPlate(x0, y0, x0 + kButtonW, y0 + kButtonH, 0.65F);
                fo4::Text(960.0F, TextTop(y0, kButtonH, 26.0F), 26.0F, label, uicolors::OnHighlight(theme::DarkOnGold), false, 0.0F, Align::Center);
            } else {
                ShadowText(960.0F, TextTop(y0, kButtonH, 26.0F), 26.0F, label, usable(i) ? theme::Hud(theme::Ink) : theme::Unavailable, false, 0.0F, Align::Center);
            }
        }
        return chosen;
    }

    namespace {
        void MeterPercent(float x, float y, float value, float scale, ImU32 ink) {
            const auto mode = styles::conditionNumbers.load();
            if (mode == styles::ConditionNumbers::Off || value < 0 || !std::isfinite(value)) return;
            const auto label = styles::ConditionPercent(value);
            const float tw = TextWidth(18 * scale, label);
            if (tw > 144 * scale) return;
            const float tx = styles::ConditionTextX(mode, x, 160 * scale, tw, 8 * scale);
            Canvas()->AddRectFilled(Stage(tx - 3, y + 2), Stage(tx + tw + 3, y + 22 * scale), IM_COL32(0, 0, 0, ((ink >> 24) * 155 / 255)));
            ShadowText(tx, y + scale, 18 * scale, label, ink, false, 0.f, Align::Left);
        }
    }

    void ConditionMeter(float x0, float y0, float condition) {
        ConditionMeter(x0, y0, condition, 1.0F, {theme::MeterBack, theme::Hud(theme::Gold), theme::Hud(theme::Ink)});
    }

    void ConditionMeter(float x0, float y0, float condition, float scale, const MeterInks& inks) {
        ConditionMeter(x0, y0, condition, scale, inks, 0.0F);
    }

    void ConditionMeter(float x0, float y0, float condition, float threshold) {
        ConditionMeter(x0, y0, condition, 1.0F, {theme::MeterBack, theme::Hud(theme::Gold), theme::Hud(theme::Ink)}, threshold);
    }

    void ConditionMeter(float x0, float y0, float condition, float scale, const MeterInks& inks, float threshold) {
        const auto at = [&](float x, float y) { return Stage(x0 + x * scale, y0 + y * scale); };
        auto* list = Canvas();
        list->AddRectFilled(at(0, 0), at(160, 24), inks.back);
        const auto fill = core::inventory::ConditionBar(condition);
        constexpr float kL = 7.1F, kR = 154.4F;
        if (fill.dim <= 0.0F) list->AddQuadFilled(at(129, 1.5F), at(157, 1.5F), at(31.5F, 22.5F), at(3, 22.5F), inks.ink);
        else if (threshold > 0 && threshold < 1 && condition <= 1) {
            list->PushClipRect(at(kR - (kR - kL) * fill.dim, 4.7F), at(kR, 19.5F), true);
            styles::ConditionFill(list, at(kL, 4.7F), at(kR, 19.5F), 1, 1.0F - threshold, inks.fill, inks.fill);
            list->PopClipRect();
        } else list->AddRectFilled(at(kR - (kR - kL) * fill.dim, 4.7F), at(kR, 19.5F), inks.fill);
        if (fill.bright > 0.0F) list->AddRectFilled(at(kR - (kR - kL) * fill.bright, 9.2F), at(kR, 15), inks.ink);
        list->AddRect(at(0, 0), at(160, 24), inks.ink, 0.0F, 0, Px(1.0F));
        MeterPercent(x0, y0, condition, scale, inks.ink);
    }

    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav) {
        return fusionui::fo76::ConfirmPanel(modal, selected, nav, 0.0F);
    }

    RepairPress ConfirmPanel(const RepairModal& m, int& selected, const fo4::Nav& nav, float threshold) {
        // Repair confirm panel: box #111414 at 244 with a 1-px gold edge at 191,
        // no screen dim; the question 28 bold gold from y 7.45, the subtitle 28 under it; 20, the up arrow's 8.75 and 10
        // before the sources; each source a 284-wide name field right-aligned at its origin and its components 17.25 past
        // it, 38.3 apart, each on a faint cream band with the tag / lock icon before its 26-pt text, dimmed 0.65 while
        // short; 5 between sources; at most 400 tall before the list scrolls one component a step; the button bar inside
        // the box, 20 above its bottom. Width max(400, content + 32), the bar included, where any source makes the content 676.9.
        // FO4 extras: the repair ways as the confirm modal's 300 x 35 rows (pitch 41.5) when there are two or
        // more, the selected way's costs as a source named after it, and the condition row before and after.
        namespace inv = core::inventory;
        constexpr float kQuestionY = 7.45F + 4.0F, kTextLine = 34.0F, kAfterQuestion = 20.0F, kArrowH = 8.75F;
        constexpr float kRow = 38.3F, kSourceGap = 5.0F, kMaxHeight = 400.0F, kMinWidth = 400.0F, kPadding = 32.0F;
        constexpr float kSourcesWidth = 676.9F, kNameField = 284.2F, kEntryWidth = 621.45F, kBandX = 16.25F, kBandW = 321.2F;
        constexpr float kTextX = 42.0F, kIconX = 31.65F, kIconY = 17.3F, kNameFit = 280.0F, kArrowX = 607.8F;
        constexpr float kBarGap = 20.0F, kBar = 55.0F;  // 5 down to the hint strip, 50 tall
        constexpr float kRowH = 35.0F, kPitch = 41.5F, kMeterW = 160.0F, kCndArrow = 34.0F;
        const auto conditionLabel = fusionui::styles::ConditionLabel();
        const float kCnd = std::max(50.0F, TextWidth(22.0F, conditionLabel, true) + 12.0F);
        const auto header = Upper(m.header);
        const int count = static_cast<int>(m.options.size());
        const auto usable = [&](int i) { return m.options[static_cast<std::size_t>(i)].enabled; };
        selected = std::clamp(selected, 0, std::max(0, count - 1));
        if (count > 0 && !usable(selected))
            for (int i = 0; i < count; ++i)
                if (usable(i)) { selected = i; break; }
        if (nav.dy != 0 && count > 1) {
            int next = selected;
            for (int step = 0; step < count; ++step) {
                next = (next + nav.dy + count) % count;
                if (usable(next)) break;
            }
            if (usable(next)) selected = next;
        }
        const RepairOption* current = count > 0 ? &m.options[static_cast<std::size_t>(selected)] : nullptr;
        const bool ready = count == 0 || (current && current->enabled);
        const bool condition = m.before >= 0.0F;
        const bool rows = count > 1;

        struct Line {
            std::string_view name;  // the source's name on its first line, empty after
            std::uint32_t count;
            std::string text;
            bool dim, favorite, locked;
            float y;  // from the list's top, unscrolled
        };
        std::vector<Line> lines;
        float sourcesHeight = 0.0F;
        const auto addSource = [&](std::string_view name, std::uint32_t n, auto&& each) {
            if (!lines.empty()) sourcesHeight += kSourceGap;
            const std::size_t first = lines.size();
            each();
            if (lines.size() == first) lines.push_back({{}, 1, {}, false, false, false, 0.0F});
            lines[first].name = name, lines[first].count = n;
            for (std::size_t i = first; i < lines.size(); ++i) lines[i].y = sourcesHeight, sourcesHeight += kRow;
        };
        if (current && (!current->components.empty() || !current->costs.empty()))
            addSource(current->label, 1, [&] {
                for (const auto& c : current->components)
                    lines.push_back({{}, 1, inv::ComponentText(c.name, c.need, c.have), inv::ComponentShort(c.need, c.have), c.favorite, c.locked});
                for (const auto& cost : current->costs) lines.push_back({{}, 1, cost, current->costsShort, false, false});
            });
        for (const auto& source : m.sources)
            addSource(source.name, source.count, [&] {
                for (const auto& c : source.components)
                    lines.push_back({{}, 1, inv::ComponentText(c.name, c.need, c.have), inv::ComponentShort(c.need, c.have), c.favorite, c.locked});
            });

        // A list without source names (the engine's repair refusal) has no name field: its rows are centred.
        const bool named = std::ranges::any_of(lines, [](const Line& line) { return !line.name.empty(); });

        float rowW = 300.0F;
        for (const auto& option : m.options)
            rowW = std::max(rowW, TextWidth(26.0F, Upper(option.label)) + TextWidth(26.0F, option.target) + 40.0F);
        // The hint bar: CONFIRM, the alternates when set, CANCEL unless the confirm has none.
        std::array<fo4::Hint, 4> hints{};
        std::array<RepairPress, 4> meaning{};
        std::size_t shown = 0;
        const auto add = [&](fo4::Hint hint, RepairPress what) { hints[shown] = hint, meaning[shown++] = what; };
        add({FUSIONUI_PAD_A, "SPACE", m.confirm, ready}, RepairPress::Confirm);
        if (m.alt) add({FUSIONUI_PAD_X, "R", m.alt}, RepairPress::Alt);
        if (m.alt2) add({FUSIONUI_PAD_Y, "T", m.alt2}, RepairPress::Alt2);
        if (m.cancel) add({FUSIONUI_PAD_B, "TAB", m.cancel}, RepairPress::Cancel);
        const std::span bar(hints.data(), shown);
        // HintBar shrinks a row wider than the stage less 40 a side.
        const float barWidth = std::min(MeasureHints(bar, 1.0F, true).total + 2 * kHintPad, 1840.0F);

        // With repair ways listed the costs would get two rows under them; they go in a panel to the box's right instead.
        const bool side = rows && !lines.empty();
        const float content = std::max({TextWidth(28.0F, header, true), m.subtitle.empty() ? 0.0F : TextWidth(28.0F, m.subtitle), barWidth,
                                         lines.empty() || side ? 0.0F : named ? kSourcesWidth : kBandW, rows ? rowW : 0.0F, condition ? kCnd + kMeterW * 2 + kCndArrow : 0.0F});
        const float width = std::max(kMinWidth, content + kPadding);
        float head = kQuestionY - 4.0F + kTextLine + (m.subtitle.empty() ? 0.0F : kTextLine);
        if (condition) head += kAfterQuestion + 24.0F;
        if (rows) head += kAfterQuestion + static_cast<float>(count) * kPitch - (kPitch - kRowH);
        if (!m.notice.empty()) head += kAfterQuestion + kTextLine;
        const float arrowUpY = head + kAfterQuestion, listTop = arrowUpY + kArrowH + kAfterQuestion / 2;
        const float bottom = lines.empty() || side ? head : listTop + sourcesHeight;
        const float height = std::min(bottom, kMaxHeight) + kBarGap + kBar + kBarGap;
        const float barY = height - kBar - kBarGap, listBottom = barY - kBarGap;
        const float x0 = 960.0F - width / 2, y0 = 540.0F - height / 2, mid = 960.0F;
        Rect(x0, y0, x0 + width, y0 + height, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 244)));
        Canvas()->AddRect(Stage(x0, y0), Stage(x0 + width, y0 + height), WithAlpha(theme::Hud(theme::Gold), 191.0F / 255.0F), 0.0F, 0, Px(1.0F));

        const ImU32 ink = theme::Hud(theme::Ink);
        float y = y0 + kQuestionY;
        ShadowText(mid, y, 28.0F, header, theme::Hud(theme::Gold), true, 0.0F, Align::Center);
        y += kTextLine;
        if (!m.subtitle.empty()) {
            ShadowText(mid, y, 28.0F, m.subtitle, ink, false, 0.0F, Align::Center);
            y += kTextLine;
        }
        if (condition) {
            y += kAfterQuestion;
            const float meterX = mid - (kCnd + kMeterW * 2 + kCndArrow) / 2;
            ShadowText(meterX, y - 1.0F, 22.0F, conditionLabel, ink, true);
            ConditionMeter(meterX + kCnd, y, m.before, threshold);
            ShadowText(meterX + kCnd + kMeterW + kCndArrow / 2, y - 3.0F, 24.0F, ">", ink, true, 0.0F, Align::Center);
            ConditionMeter(meterX + kCnd + kMeterW + kCndArrow, y, current && current->enabled ? current->after : m.before, threshold);
            y += 24.0F;
        }

        RepairPress press = RepairPress::None;
        if (rows) {
            y += kAfterQuestion;
            const float listX = mid - rowW / 2;
            for (int i = 0; i < count; ++i) {
                const auto& option = m.options[static_cast<std::size_t>(i)];
                const float top = y + static_cast<float>(i) * kPitch;
                const bool hover = ImGui::IsMouseHoveringRect(Stage(listX, top), Stage(listX + rowW, top + kRowH));
                if (hover && option.enabled) {
                    if (MouseMoved()) selected = i;
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) press = RepairPress::Confirm;
                }
                const auto label = Upper(option.label);
                if (i == selected && option.enabled) {
                    SelectionPlate(listX, top, listX + rowW, top + kRowH, 0.65F);
                    fo4::Text(listX + 10.0F, TextTop(top, kRowH, 26.0F), 26.0F, label, uicolors::OnHighlight(theme::DarkOnGold));
                    fo4::Text(listX + rowW - 10.0F, TextTop(top, kRowH, 26.0F), 26.0F, option.target, uicolors::OnHighlight(theme::DarkOnGold), false, 0.0F, Align::Right);
                } else {
                    const ImU32 color = option.enabled ? ink : theme::Unavailable;
                    ShadowText(listX + 10.0F, TextTop(top, kRowH, 26.0F), 26.0F, label, color);
                    ShadowText(listX + rowW - 10.0F, TextTop(top, kRowH, 26.0F), 26.0F, option.target, color, false, 0.0F, Align::Right);
                }
            }
            y += static_cast<float>(count) * kPitch - (kPitch - kRowH);
        }
        if (!m.notice.empty()) {
            y += kAfterQuestion;
            ShadowText(mid, y, 26.0F, m.notice, ink, false, 0.0F, Align::Center);
        }

        if (side) {
            const auto fitted = [&](std::string_view text) { const float w = TextWidth(26.0F, text); return w > kNameFit ? 26.0F * kNameFit / w : 26.0F; };
            constexpr float kSidePad = 12.0F, kSideGap = 12.0F;
            const float sideW = kBandW + 2 * kBandX, sx0 = x0 + width + kSideGap;
            float sideH = 2 * kSidePad;
            for (const auto& line : lines) sideH += (line.name.empty() ? 0.0F : kTextLine) + (line.text.empty() ? 0.0F : kRow);
            sideH = std::min(sideH, 1060.0F - y0);
            Rect(sx0, y0, sx0 + sideW, y0 + sideH, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 244)));
            Canvas()->AddRect(Stage(sx0, y0), Stage(sx0 + sideW, y0 + sideH), WithAlpha(theme::Hud(theme::Gold), 191.0F / 255.0F), 0.0F, 0, Px(1.0F));
            float rowY = y0 + kSidePad;
            for (const auto& line : lines) {
                const float need = (line.name.empty() ? 0.0F : kTextLine) + (line.text.empty() ? 0.0F : kRow);
                if (rowY + need > y0 + sideH - kSidePad + 0.5F) break;
                if (!line.name.empty()) {
                    const auto name = Upper(inv::SourceText(line.name, line.count));
                    ShadowText(sx0 + sideW / 2, rowY, fitted(name), name, theme::Hud(theme::Gold), true, 0.0F, Align::Center);
                    rowY += kTextLine;
                }
                if (line.text.empty()) continue;
                Rect(sx0 + kBandX, rowY, sx0 + kBandX + kBandW, rowY + 37.8F, WithAlpha(ink, 25.0F / 255.0F));
                const ImU32 color = line.dim ? WithAlpha(ink, 0.65F) : ink;
                const float origin = sx0;
                if (line.favorite) ShadowIcon("item.tagged", origin + kIconX, rowY + kIconY, 15.0F, ink);
                else if (line.locked) ShadowIcon("item.locked", origin + kIconX, rowY + kIconY, 16.0F, ink);
                ShadowText(origin + kTextX, rowY + 1.5F, fitted(line.text), line.text, color);
                rowY += kRow;
            }
        } else if (!lines.empty()) {
            auto* storage = ImGui::GetStateStorage();
            const auto id = ImGui::GetID(header.c_str());
            const float room = listBottom - listTop;
            // The last top line that still shows the end (sources sit 5 apart, so lines aren't evenly spaced).
            int lastTop = static_cast<int>(lines.size()) - 1;
            while (lastTop > 0 && lines.back().y + kRow - lines[static_cast<std::size_t>(lastTop - 1)].y <= room + 0.5F) --lastTop;
            const int visible = static_cast<int>(lines.size()) - lastTop;
            int top = storage->GetInt(id);
            if (lastTop > 0) {
                if (ImGui::IsMouseHoveringRect(Stage(x0, y0), Stage(x0 + width, y0 + height))) top -= static_cast<int>(ImGui::GetIO().MouseWheel);
                if (!rows) top += nav.dy;
            }
            top = inv::ScrollTop(top, static_cast<int>(lines.size()), visible);
            // Scroll arrows: 17.5 x 8.75, at x 607.8 of the box; each shows only while it can move.
            const auto arrow = [&](float topY, bool shown, bool up) {
                if (!shown) return false;
                const float ax = named ? x0 + kArrowX : mid, ay = y0 + topY;
                Canvas()->AddTriangleFilled(Stage(ax - 8.75F, up ? ay + kArrowH : ay), Stage(ax + 8.75F, up ? ay + kArrowH : ay),
                                            Stage(ax, up ? ay : ay + kArrowH), ink);
                return ImGui::IsMouseHoveringRect(Stage(ax - 14.0F, ay - 4.0F), Stage(ax + 14.0F, ay + kArrowH + 4.0F)) &&
                       ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            };
            if (arrow(arrowUpY, top > 0, true)) --top;
            if (arrow(listBottom - kArrowH, top < lastTop, false)) ++top;
            top = inv::ScrollTop(top, static_cast<int>(lines.size()), visible);
            storage->SetInt(id, top);
            // A source's origin: kEntryWidth centred about the name field's right edge.
            const float origin = named ? mid + kNameField - kEntryWidth / 2 : mid - kBandX - kBandW / 2;
            const float offset = lines[static_cast<std::size_t>(top)].y;
            const auto fitted = [&](std::string_view text) { const float w = TextWidth(26.0F, text); return w > kNameFit ? 26.0F * kNameFit / w : 26.0F; };
            for (int i = top; i < static_cast<int>(lines.size()); ++i) {
                const auto& line = lines[static_cast<std::size_t>(i)];
                const float rowY = y0 + listTop + line.y - offset;
                if (line.y - offset + kRow > room + 0.5F) break;
                if (!line.name.empty()) {
                    const auto name = inv::SourceText(line.name, line.count);
                    ShadowText(origin - 1.8F, rowY + 2.0F, fitted(name), name, ink, false, 0.0F, Align::Right);
                }
                if (line.text.empty()) continue;
                Rect(origin + kBandX, rowY, origin + kBandX + kBandW, rowY + 37.8F, WithAlpha(ink, 25.0F / 255.0F));
                const ImU32 color = line.dim ? WithAlpha(ink, 0.65F) : ink;
                if (line.favorite) ShadowIcon("item.tagged", origin + kIconX, rowY + kIconY, 15.0F, ink);
                else if (line.locked) ShadowIcon("item.locked", origin + kIconX, rowY + kIconY, 16.0F, ink);
                ShadowText(origin + kTextX, rowY + 1.5F, fitted(line.text), line.text, color);
            }
        }

        const int clicked = HintBar(bar, y0 + barY, mid, ink, 1.0F, true);
        if (clicked >= 0) press = meaning[static_cast<std::size_t>(clicked)];
        else if ((nav.accept || ImGui::IsKeyPressed(ImGuiKey_Space, false)) && press == RepairPress::None) press = RepairPress::Confirm;
        else if (m.alt && (ImGui::IsKeyPressed(ImGuiKey_R, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false))) press = RepairPress::Alt;
        else if (m.alt2 && (ImGui::IsKeyPressed(ImGuiKey_T, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false))) press = RepairPress::Alt2;
        else if (m.cancel && nav.cancel) press = RepairPress::Cancel;
        return press == RepairPress::Confirm && !ready ? RepairPress::None : press;
    }
}

namespace fusionui::fo76 {
    // The export for plugins built before HintBar took `interactive`; without it they crash drawing a hint bar.
    int HintBar(std::span<const fo4::Hint> hints, float y, float centerX, ImU32 ink, float scale, bool boldLabels) {
        return HintBar(hints, y, centerX, ink, scale, boldLabels, true);
    }
}
