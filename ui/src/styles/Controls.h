#pragma once
#include "styles/HudDraw.h"
#include "fusionui/screens/Keypad.h"
#include "core/FrameBacking.h"
#include "fusionui/fo76/Theme.h"
#include <span>
#include <optional>
#include <string>
#include <vector>

namespace fusionui::styles::controls {
    using namespace hudDraw;
    struct Rect { float x, y, width, height; };
    inline bool Hover(Rect rect) { return ImGui::IsMouseHoveringRect(At(rect.x, rect.y), At(rect.x + rect.width, rect.y + rect.height)); }
    inline bool Click(Rect rect) { return Hover(rect) && ImGui::IsMouseClicked(ImGuiMouseButton_Left); }

    // The measured FO4 bracketed bar, scaled onto this canvas' 720-line units; FO4 centres it, so align is ignored.
    inline int Fo4Hints(std::span<const fo4::Hint> hints, float y, float anchor, std::optional<bool> gamepad) {
        const float s = Scale();
        kit::HintBarStyle style;
        for (float* v : {&style.height, &style.keySize, &style.keyDy, &style.labelSize, &style.labelDy, &style.keyPad, &style.keyGap,
                         &style.tailPad, &style.spacing, &style.bracketWidth, &style.bracketThickness, &style.bracketGap, &style.glyphRadius, &style.pad})
            *v *= s;
        style.centerX = anchor < 0 ? kit::CurrentStage().w / 2 : anchor * s;
        style.gamepad = gamepad;
        return kit::HintBar(hints, y * s, style);
    }

    // Starfield's ButtonBarComponent: each hint its action in capitals ($MAIN_Font_Bold) and then its key in a thin
    // rounded box 36 units square (a pad's glyph without the box), hints 205 apart at most, the row 29 tall from `y`.
    inline int StarfieldHints(std::span<const fo4::Hint> hints, float y, ImU32 ink, bool interactive, float anchor, fo4::Align align, bool pad) {
        constexpr float kLabel = 12, kKey = 10, kBox = 24, kGap = 5, kSpacing = 18;
        const auto upper = [](std::string_view text) {
            std::string out(text);
            for (auto& c : out)
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            return out;
        };
        const auto keyWidth = [&](const fo4::Hint& hint) {
            if (pad && hint.padButton < FUSIONUI_PAD_COUNT) return common::PadGlyphWidth(Px(10), hint.padButton) / Px(1);
            return std::max(kBox, TextWidth(kKey, upper(hint.key ? hint.key : ""), true) + 12);
        };
        std::vector<float> widths;
        float total = 0;
        for (const auto& hint : hints) {
            widths.push_back(TextWidth(kLabel, upper(hint.label ? hint.label : ""), true) + kGap + keyWidth(hint));
            total += widths.back() + (widths.size() > 1 ? kSpacing : 0);
        }
        const float stage = kit::CurrentStage().w / Scale();
        float x = (anchor < 0 ? stage / 2 : anchor) - total * (align == fo4::Align::Right ? 1.0F : align == fo4::Align::Center ? 0.5F : 0.0F);
        const float em = core::styles::FontEm(modern::theme::Family::Starfield, true), top = y + (29 - kBox) / 2;
        int clicked = -1;
        for (std::size_t i = 0; i < hints.size(); ++i) {
            const auto& hint = hints[i];
            const auto color = Fade(ink, hint.enabled ? 1.0F : 0.35F);
            const Rect box{x - 3, top - 3, widths[i] + 6, kBox + 6};
            if (hint.enabled && interactive && Hover(box)) Box(box.x, box.y, box.width, box.height, Fade(color, 0.12F));
            const auto label = upper(hint.label ? hint.label : "");
            Text(x, top + (kBox - kLabel * em) / 2, kLabel, label, color, Align::Left, true);
            const float keyX = x + TextWidth(kLabel, label, true) + kGap, width = keyWidth(hint);
            const auto keyInk = Fade(color, hint.flashing ? kit::HintFlash(ImGui::GetTime()) : 1.0F);
            if (pad && hint.padButton < FUSIONUI_PAD_COUNT) {
                common::PadGlyph(kit::Canvas(), At(keyX + width / 2, top + kBox / 2), Px(10), hint.padButton, keyInk);
            } else {
                kit::Canvas()->AddRect(At(keyX, top), At(keyX + width, top + kBox), keyInk, Px(4.5F), 0, Px(1));
                Text(keyX + width / 2, top + (kBox - kKey * em) / 2, kKey, upper(hint.key ? hint.key : ""), keyInk, Align::Center, true);
            }
            if (hint.enabled && interactive && Click(box)) clicked = static_cast<int>(i);
            x += widths[i] + kSpacing;
        }
        return clicked;
    }

    inline int Hints(std::span<const fo4::Hint> hints, float y, ImU32 ink, bool interactive = true, float anchor = -1, fo4::Align align = fo4::Align::Center, std::optional<bool> gamepad = std::nullopt) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (core::framebacking::UsesFo4HintBar(family)) return Fo4Hints(hints, y, anchor, gamepad);
        if (family == modern::theme::Family::Fallout76) {
            // FO76's own BSButtonHintBar, centred like FO4's (align is ignored). Its metrics are 1080-line units; the row
            // shifts up 10.1 so a row at the inspect card's 673 lands on that card's FO76 bar (994.4).
            const float s = Scale();
            const int clicked = fo76::HintBar(hints, (y - 10.1F) * s, anchor < 0 ? kit::CurrentStage().w / 2 : anchor * s,
                                              fo76::theme::Hud(fo76::theme::Ink), s / 1.5F);
            return interactive ? clicked : -1;
        }
        const bool pad = gamepad.value_or(common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD);
        if (family == modern::theme::Family::Starfield) return StarfieldHints(hints, y, ink, interactive, anchor, align, pad);
        // FO3 / FNV write a hint as its label then the key and a parenthesis ("Accept  A)"), with no frame. Their menu font
        // (wide, thin monospace) ran the Pip-Boy's row across the screen and was lost over a bright world, so the row takes
        // FO4's hint-bar face (condensed bold) a little under FO4's hint size, over a tight dark drop shadow (the menus'
        // softer one filled the gaps between condensed letters) with a little tracking to keep the letters apart.
        const bool classic = family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas;
        const float keySize = classic ? 16.0F : 13.0F, labelSize = classic ? 16.0F : 14.0F;
        const auto keyText = [&](const fo4::Hint& hint) { return std::string(hint.key ? hint.key : "") + (classic ? ")" : ""); };
        const float s = Scale();
        constexpr float kClassicTracking = 0.5F;
        const auto measure = [&](float size, std::string_view text) {
            return classic ? kit::TextWidth(size * s, text, true, kClassicTracking * s) / s : TextWidth(size, text, false);
        };
        const auto write = [&](float tx, float ty, float size, std::string_view text, ImU32 color) {
            if (!classic) return Text(tx, ty, size, text, color, Align::Left, false);
            constexpr fo76::DropShadow kClassicHintShadow{IM_COL32(0, 0, 0, 255), 45.0F, 1.0F, 2.0F, 2.5F};
            const auto at = [&](ImVec2 offset, ImU32 ink) {
                kit::Text(tx * s + offset.x / kit::Px(1), ty * s + offset.y / kit::Px(1), size * s, text, ink, true, kClassicTracking * s);
            };
            fo76::ShadowLayers(kClassicHintShadow, static_cast<float>(color >> IM_COL32_A_SHIFT) / 255, at);
            at({}, color);
        };
        std::vector<float> widths;
        float total = 0;
        for (const auto& hint : hints) {
            const float key = pad && hint.padButton < FUSIONUI_PAD_COUNT ? common::PadGlyphWidth(Px(9), hint.padButton) / Px(1) : measure(keySize, keyText(hint)) + 8;
            const float width = key + measure(labelSize, hint.label ? hint.label : "") + (classic ? 20.0F : 26.0F);
            widths.push_back(width);
            total += width;
        }
        const float fit = total > (kit::CurrentStage().w / Scale()) - 40 ? ((kit::CurrentStage().w / Scale()) - 40) / total : 1;
        float x = (anchor < 0 ? (kit::CurrentStage().w / Scale()) / 2 : anchor) - total * fit * (align == fo4::Align::Right ? 1.0F : align == fo4::Align::Center ? 0.5F : 0.0F);
        int clicked = -1;
        for (std::size_t i = 0; i < hints.size(); ++i) {
            const auto& hint = hints[i];
            const float width = widths[i] * fit;
            const auto color = Fade(ink, hint.enabled ? 1.0F : 0.35F);
            const Rect box{x, y, width - 5 * fit, 29 * fit};
            if (hint.enabled && interactive && Hover(box)) Box(x, y, box.width, box.height, Fade(color, 0.15F));
            const float flash = hint.flashing ? kit::HintFlash(ImGui::GetTime()) : 1;
            const auto label = std::string_view(hint.label ? hint.label : "");
            // Classic: the label first and the key after it; otherwise the framed key first.
            const float labelWidth = classic ? measure(labelSize * fit, label) + 8 * fit : 0;
            const float keyX = x + labelWidth;
            float keyWidth;
            if (pad && hint.padButton < FUSIONUI_PAD_COUNT) {
                keyWidth = common::PadGlyphWidth(Px(9 * fit), hint.padButton) / Px(1);
                common::PadGlyph(kit::Canvas(), At(keyX + keyWidth / 2 + 3 * fit, y + 14 * fit), Px(9 * fit), hint.padButton, Fade(color, flash));
            } else {
                const auto key = keyText(hint);
                keyWidth = measure(keySize * fit, key) + 8 * fit;
                write(keyX + (classic ? 0.0F : 4 * fit), y + (classic ? 4 : 6) * fit, keySize * fit, key, Fade(color, flash));
                if (!classic) {
                    Line(x, y + 3 * fit, x, y + 25 * fit, color);
                    Line(x + keyWidth, y + 3 * fit, x + keyWidth, y + 25 * fit, color);
                }
            }
            if (classic) write(x, y + 4 * fit, labelSize * fit, label, color);
            else write(x + keyWidth + 9 * fit, y + 5 * fit, labelSize * fit, label, color);
            if (hint.enabled && interactive && Click(box)) clicked = static_cast<int>(i);
            x += width;
        }
        return clicked;
    }

    inline screens::KeypadOutcome KeypadKeys(screens::KeypadModel& model) {
        namespace kp = core::keypad;
        screens::KeypadOutcome outcome;
        const auto press = [&](kp::Key key) {
            if (auto result = model.Press(key); result.kind != screens::KeypadOutcome::Kind::None) outcome = std::move(result);
        };
        const auto once = [](std::initializer_list<ImGuiKey> keys) {
            for (const auto key : keys)
                if (ImGui::IsKeyPressed(key, false)) return true;
            return false;
        };
        const auto nav = fo4::ReadNav();
        if (nav.dy < 0) press(kp::Key::Up);
        if (nav.dy > 0) press(kp::Key::Down);
        if (nav.dx < 0) press(kp::Key::Left);
        if (nav.dx > 0) press(kp::Key::Right);
        for (int digit = 0; digit <= 9; ++digit)
            if (once({static_cast<ImGuiKey>(ImGuiKey_0 + digit), static_cast<ImGuiKey>(ImGuiKey_Keypad0 + digit)})) model.Digit(digit);
        if (once({ImGuiKey_Space, ImGuiKey_GamepadFaceDown})) press(kp::Key::Select);
        if (once({ImGuiKey_Backspace, ImGuiKey_GamepadFaceLeft})) press(kp::Key::Delete);
        if (once({ImGuiKey_Delete})) press(kp::Key::Clear);
        if (once({ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_GamepadFaceUp})) press(kp::Key::Submit);
        if (nav.cancel) press(kp::Key::Cancel);

        return outcome;
    }
}
