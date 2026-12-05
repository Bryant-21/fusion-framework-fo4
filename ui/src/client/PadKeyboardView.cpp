#include "client/PadKeyboardView.h"
#include "fusionui/Common.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <string>

namespace fusionui::client {
    namespace {
        using modern::theme::Family;

        ImU32 Hud(int alpha = 255) { return (fo76::theme::MenuInk() & ~IM_COL32_A_MASK) | static_cast<ImU32>(alpha) << IM_COL32_A_SHIFT; }

        // One palette per look: Modern uses the tool theme's ramp and accent, the game looks draw in the client's ink (the HUD colour, FO76's under the Fallout 76 scheme).
        struct Palette {
            ImU32 panel, rule, field, fieldRule, key, functionKey, keyRule, text, muted, selected, onSelected, lit;
            float rounding;
            bool outlineKeys, topRuleOnly;
        };

        Palette PaletteFor(Family family, float scale) {
            namespace t = modern::theme;
            if (family == Family::Modern)
                return {t::Backdrop(t::Background), t::Border, t::Input, t::Border, t::Surface, t::Sidebar, 0, t::Text, t::Muted,
                        t::Accent, t::OnAccent, t::AccentSoft, 8.0F * scale, false, false};
            const ImU32 black = t::Backdrop(IM_COL32(0, 0, 0, 235));
            if (family == Family::Fallout76)
                return {black, Hud(200), Hud(16), 0, Hud(30), Hud(16), 0, Hud(), Hud(150), Hud(), IM_COL32(0, 0, 0, 255), Hud(80),
                        0.0F, false, true};
            return {black, Hud(170), Hud(10), Hud(110), Hud(22), Hud(10), Hud(80), Hud(), Hud(150), Hud(), IM_COL32(0, 0, 0, 255),
                    Hud(80), 0.0F, true, false};
        }

        void Centered(ImDrawList* list, ImFont* font, float size, ImVec2 min, ImVec2 max, ImU32 color, const char* text) {
            const auto extent = font->CalcTextSizeA(size, FLT_MAX, 0.0F, text);
            list->AddText(font, size, {ImTrunc((min.x + max.x - extent.x) / 2), ImTrunc((min.y + max.y - extent.y) / 2)}, color, text);
        }

        // The secondary character in a key's corner: a letter's &123 digit, a punctuation key's other shift state.
        char CornerHint(const core::PadKeyboard& keyboard, const core::PadKey& key) {
            if (key.action != core::PadKeyAction::Char || keyboard.Symbols()) return 0;
            if (std::isalpha(static_cast<unsigned char>(key.normal))) return std::isdigit(static_cast<unsigned char>(key.symbol)) ? key.symbol : 0;
            return keyboard.Shifted() ? key.normal : key.shifted;
        }

        // Shift and Enter are drawn, not typed: the game fonts' fallback arrows come out thin and undersized.
        void ShiftGlyph(ImDrawList* list, ImVec2 c, float s, ImU32 ink, bool filled, float thickness) {
            const float stem = s * 0.45F;
            const ImVec2 points[]{{c.x, c.y - s}, {c.x + s, c.y}, {c.x + stem, c.y}, {c.x + stem, c.y + s},
                                  {c.x - stem, c.y + s}, {c.x - stem, c.y}, {c.x - s, c.y}};
            if (filled) list->AddConcavePolyFilled(points, IM_ARRAYSIZE(points), ink);
            else list->AddPolyline(points, IM_ARRAYSIZE(points), ink, ImDrawFlags_Closed, thickness);
        }

        void EnterGlyph(ImDrawList* list, ImVec2 c, float s, ImU32 ink, float thickness) {
            const ImVec2 line[]{{c.x + s, c.y - s * 0.8F}, {c.x + s, c.y + s * 0.3F}, {c.x - s * 0.5F, c.y + s * 0.3F}};
            list->AddPolyline(line, IM_ARRAYSIZE(line), ink, ImDrawFlags_None, thickness);
            list->AddTriangleFilled({c.x - s, c.y + s * 0.3F}, {c.x - s * 0.4F, c.y - s * 0.3F}, {c.x - s * 0.4F, c.y + s * 0.9F}, ink);
        }

        const char* Label(const core::PadKeyboard& keyboard, const core::PadKey& key) {
            if (key.action == core::PadKeyAction::Symbols) return keyboard.Symbols() ? "abc" : key.label;
            return key.label;
        }

        // What the controller is typing into, with its caret, so it stays readable wherever the field itself is.
        void DrawField(ImDrawList* list, ImFont* font, float size, ImVec2 min, ImVec2 max, const Palette& p, float scale) {
            list->AddRectFilled(min, max, p.field, p.rounding);
            if (p.fieldRule) list->AddRect(min, max, p.fieldRule, p.rounding, 0, scale);
            auto& g = *GImGui;
            auto& state = g.InputTextState;
            if (state.ID == 0 || state.ID != g.ActiveId) return;
            const std::string raw(state.TextSrc ? state.TextSrc : state.GetText(), static_cast<std::size_t>(state.TextLen));
            const bool password = (state.Flags & ImGuiInputTextFlags_Password) != 0;
            const std::string text = password ? std::string(static_cast<std::size_t>(ImTextCountCharsFromUtf8(raw.c_str(), nullptr)), '*') : raw;
            const auto shown = [&](int byte) {
                byte = std::clamp(byte, 0, state.TextLen);
                return password ? ImTextCountCharsFromUtf8(raw.c_str(), raw.c_str() + byte) : byte;
            };
            const auto xAt = [&](int byte) { return font->CalcTextSizeA(size, FLT_MAX, 0.0F, text.c_str(), text.c_str() + shown(byte)).x; };
            const float inset = 12.0F * scale;
            const float caretX = xAt(state.GetCursorPos());
            const float room = max.x - min.x - 2 * inset;
            const float scroll = std::max(0.0F, caretX - room + 2 * scale);
            const ImVec2 at{min.x + inset - scroll, ImTrunc((min.y + max.y - size) / 2)};
            list->PushClipRect({min.x + inset / 2, min.y}, {max.x - inset / 2, max.y}, true);
            // A selection (focusing a field selects all of it) is what the next key replaces, so show it.
            if (state.HasSelection()) {
                const float a = xAt(state.GetSelectionStart()), b = xAt(state.GetSelectionEnd());
                list->AddRectFilled({at.x + std::min(a, b), at.y - 2 * scale}, {at.x + std::max(a, b), at.y + size + 2 * scale}, p.lit);
            }
            list->AddText(font, size, at, p.text, text.c_str());
            list->AddRectFilled({at.x + caretX, at.y - 2 * scale}, {at.x + caretX + 2 * scale, at.y + size + 2 * scale}, p.text);
            list->PopClipRect();
        }
    }

    void DrawPadKeyboard(const core::PadKeyboard& keyboard, float scale) {
        const auto& io = ImGui::GetIO();
        const auto rows = core::PadKeyboard::Rows();
        const auto family = modern::theme::CurrentAppearance().family;
        // Unscaled 1080p metrics on a 4px grid: letter keys 56x56, function keys 88 wide, 8 between keys.
        const float fit = std::min(scale, io.DisplaySize.x * 0.96F / 856.0F);
        const float gap = 8.0F * fit, pad = 16.0F * fit, keyH = 56.0F * fit, fieldH = 48.0F * fit, fieldGap = 12.0F * fit;
        const float pitch = 32.0F * fit;  // one grid column; a letter spans two
        const ImVec2 size{core::PadKeyboard::kColumns * pitch - gap + 2 * pad,
                          fieldH + fieldGap + static_cast<float>(rows.size()) * (keyH + gap) - gap + 2 * pad};
        // Stay clear of the field being typed into: dock to whichever screen half it is not in.
        const float fieldY = GImGui->PlatformImeData.InputPos.y;
        const float margin = 24.0F * scale;
        const ImVec2 origin{ImTrunc((io.DisplaySize.x - size.x) / 2),
                            ImTrunc(fieldY > io.DisplaySize.y / 2 ? margin : io.DisplaySize.y - size.y - margin)};
        const auto p = PaletteFor(family, fit);

        auto* list = ImGui::GetForegroundDrawList();
        auto* font = modern::theme::CurrentFonts().body ? modern::theme::CurrentFonts().body : ImGui::GetFont();
        const float letterSize = 22.0F * fit, labelSize = 17.0F * fit, hintSize = 13.0F * fit, badge = 8.0F * fit;
        const ImVec2 end{origin.x + size.x, origin.y + size.y};
        list->AddRectFilled(origin, end, p.panel, p.rounding * 1.5F);
        if (p.topRuleOnly) list->AddRectFilled(origin, {end.x, origin.y + 2 * fit}, p.rule);
        else list->AddRect(origin, end, p.rule, p.rounding * 1.5F, 0, fit);

        // Field row: the typed text, then B and what it does here.
        const char* backLabel = keyboard.BackCancels() ? "Cancel" : "Close";
        const float backW = font->CalcTextSizeA(labelSize, FLT_MAX, 0.0F, backLabel).x + 2 * badge + 8 * fit;
        const ImVec2 fieldMin{origin.x + pad, origin.y + pad};
        const ImVec2 fieldMax{end.x - pad - backW - 16 * fit, fieldMin.y + fieldH};
        DrawField(list, font, letterSize, fieldMin, fieldMax, p, fit);
        const float backY = fieldMin.y + fieldH / 2;
        common::PadGlyph(list, {end.x - pad - backW + badge, backY}, badge, FUSIONUI_PAD_B, p.text);
        list->AddText(font, labelSize, {end.x - pad - backW + 2 * badge + 8 * fit, ImTrunc(backY - labelSize / 2)}, p.muted, backLabel);

        const float keysY = fieldMin.y + fieldH + fieldGap;
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const auto row = rows[r];
            for (std::size_t i = 0; i < row.size(); ++i) {
                const auto& key = row[i];
                const ImVec2 min{origin.x + pad + static_cast<float>(core::PadKeyboard::KeyStart(row, i)) * pitch,
                                 keysY + static_cast<float>(r) * (keyH + gap)};
                const ImVec2 max{min.x + key.span * pitch - gap, min.y + keyH};
                const bool focused = &key == &keyboard.Focused();
                const bool isChar = key.action == core::PadKeyAction::Char;
                const bool lit = (key.action == core::PadKeyAction::Shift && keyboard.Shifted()) ||
                                 (key.action == core::PadKeyAction::Symbols && keyboard.Symbols());
                const ImU32 ink = focused ? p.onSelected : p.text;
                list->AddRectFilled(min, max, focused ? p.selected : lit ? p.lit : isChar ? p.key : p.functionKey, p.rounding);
                if (p.outlineKeys && !focused) list->AddRect(min, max, p.keyRule, p.rounding, 0, fit);

                if (isChar) {
                    const char text[2]{keyboard.Character(key), 0};
                    Centered(list, font, letterSize, min, max, ink, text);
                    if (const char hint = CornerHint(keyboard, key)) {
                        const char corner[2]{hint, 0};
                        list->AddText(font, hintSize, {min.x + 6 * fit, min.y + 4 * fit}, focused ? p.onSelected : p.muted, corner);
                    }
                } else {
                    const ImVec2 center{(min.x + max.x) / 2, (min.y + max.y) / 2};
                    if (key.action == core::PadKeyAction::Shift) {
                        ShiftGlyph(list, center, 9 * fit, ink, keyboard.Shifted(), 1.5F * fit);
                        if (keyboard.CapsLocked())
                            list->AddRectFilled({center.x - 8 * fit, center.y + 14 * fit}, {center.x + 8 * fit, center.y + 16 * fit}, ink);
                    } else if (key.action == core::PadKeyAction::Done) {
                        EnterGlyph(list, center, 9 * fit, ink, 2 * fit);
                    } else {
                        Centered(list, font, labelSize, min, max, ink, Label(keyboard, key));
                    }
                }
                if (key.badge != core::kNoPadBadge)
                    common::PadGlyph(list, {max.x - 6 * fit - common::PadGlyphWidth(badge, key.badge) / 2, min.y + 6 * fit + badge}, badge,
                                     key.badge, ink);
            }
        }
    }
}
