#pragma once
#include "styles/HudDraw.h"
#include "fusionui/screens/Keypad.h"
#include "core/FrameBacking.h"
#include "core/MainMenuLayout.h"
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
    // Whether the moving pointer selects the row under it: not while a button is held, or a slider's drag would leave its row.
    inline bool PointerSelects() {
        const auto delta = ImGui::GetIO().MouseDelta;
        return (delta.x != 0.0F || delta.y != 0.0F) && !ImGui::IsMouseDown(ImGuiMouseButton_Left);
    }
    // Where the mouse drags row `row`'s slider, whose bar runs from x0 to x1 (pixels) in the row between y0 and y1. The press
    // must land on the bar; the drag then goes on wherever the pointer is.
    inline std::optional<float> DragSlider(int row, float x0, float x1, float y0, float y1) {
        static int held = -1;
        const float reach = Px(8);
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            if (ImGui::IsMouseHoveringRect({x0 - reach, y0}, {x1 + reach, y1})) held = row;
            else if (held == row) held = -1;
        }
        if (held != row) return std::nullopt;
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) return held = -1, std::nullopt;
        return core::mainmenu::SliderAt(ImGui::GetIO().MousePos.x, x0, x1);
    }
    inline bool HoverHint(Rect rect) {
        if (!Hover(rect)) return false;
        common::ClaimPointer(At(rect.x, rect.y), At(rect.x + rect.width, rect.y + rect.height));
        return true;
    }

    // The measured FO4 bracketed bar, scaled onto this canvas' 720-line units; FO4 centres it, so align is ignored.
    inline int Fo4Hints(std::span<const kit::Hint> hints, float y, float anchor, std::optional<bool> gamepad, bool interactive) {
        const float s = Scale();
        kit::HintBarStyle style;
        for (float* v : {&style.height, &style.keySize, &style.keyDy, &style.labelSize, &style.labelDy, &style.keyPad, &style.keyGap,
                         &style.tailPad, &style.spacing, &style.bracketWidth, &style.bracketThickness, &style.bracketGap, &style.glyphRadius, &style.pad})
            *v *= s;
        style.centerX = anchor < 0 ? kit::CurrentStage().w / 2 : anchor * s;
        style.gamepad = gamepad;
        style.interactive = interactive;
        return kit::HintBar(hints, y * s, style);
    }

    // Starfield's ButtonBarComponent: each hint is its action in capitals ($MAIN_Font_Bold), then its key in a thin
    // rounded box 36 units square (a pad's glyph has no box). Hints are 205 apart at most, and the row is 29 tall from `y`.
    inline int StarfieldHints(std::span<const kit::Hint> hints, float y, ImU32 ink, bool interactive, float anchor, kit::Align align, bool pad) {
        const auto upper = [](std::string_view text) {
            std::string out(text);
            for (auto& c : out)
                if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
            return out;
        };
        // A row wider than the stage, less 40 units a side, draws again evenly smaller.
        const float room = kit::CurrentStage().w / Scale() - 80;
        float fit = 1;
        std::vector<float> widths;
        float total = 0;
        float kLabel = 12, kKey = 10, kBox = 24, kGap = 5, kSpacing = 18;
        for (int pass = 0; pass < 2; ++pass) {
            kLabel = 12 * fit, kKey = 10 * fit, kBox = 24 * fit, kGap = 5 * fit, kSpacing = 18 * fit;
            const auto keyWidth = [&](const kit::Hint& hint) {
                if (pad && common::IsPadGlyph(hint.padButton)) return common::PadGlyphWidth(Px(10 * fit), hint.padButton) / Px(1);
                return std::max(kBox, TextWidth(kKey, upper(hint.key ? hint.key : ""), true) + 12 * fit);
            };
            widths.clear();
            total = 0;
            for (const auto& hint : hints) {
                widths.push_back(TextWidth(kLabel, upper(hint.label ? hint.label : ""), true) + kGap + keyWidth(hint));
                total += widths.back() + (widths.size() > 1 ? kSpacing : 0);
            }
            if (pass == 0 && total > room) fit = room / total;
            else break;
        }
        const auto keyWidth = [&](std::size_t i) { return widths[i] - TextWidth(kLabel, upper(hints[i].label ? hints[i].label : ""), true) - kGap; };
        float x = (anchor < 0 ? kit::CurrentStage().w / Scale() / 2 : anchor) - total * (align == kit::Align::Right ? 1.0F : align == kit::Align::Center ? 0.5F : 0.0F);
        const float em = core::styles::FontEm(modern::theme::Family::Starfield, true), top = y + (29 * fit - kBox) / 2;
        int clicked = -1;
        for (std::size_t i = 0; i < hints.size(); ++i) {
            const auto& hint = hints[i];
            const auto color = Fade(ink, hint.enabled ? 1.0F : 0.35F);
            const Rect box{x - 3, top - 3, widths[i] + 6, kBox + 6};
            if (hint.enabled && interactive && HoverHint(box)) Box(box.x, box.y, box.width, box.height, Fade(color, 0.12F));
            const auto label = upper(hint.label ? hint.label : "");
            Text(x, top + (kBox - kLabel * em) / 2, kLabel, label, color, Align::Left, true);
            const float keyX = x + TextWidth(kLabel, label, true) + kGap, width = keyWidth(i);
            const auto keyInk = Fade(color, hint.flashing ? kit::HintFlash(ImGui::GetTime()) : 1.0F);
            if (pad && common::IsPadGlyph(hint.padButton)) {
                common::PadGlyph(kit::Canvas(), At(keyX + width / 2, top + kBox / 2), Px(10 * fit), hint.padButton, keyInk);
            } else {
                kit::Canvas()->AddRect(At(keyX, top), At(keyX + width, top + kBox), keyInk, Px(4.5F * fit), 0, Px(1));
                Text(keyX + width / 2, top + (kBox - kKey * em) / 2, kKey, upper(hint.key ? hint.key : ""), keyInk, Align::Center, true);
            }
            if (hint.enabled && interactive && Click(box)) clicked = static_cast<int>(i);
            x += widths[i] + kSpacing;
        }
        return clicked;
    }

    inline int Hints(std::span<const kit::Hint> hints, float y, ImU32 ink, bool interactive = true, float anchor = -1, kit::Align align = kit::Align::Center, std::optional<bool> gamepad = std::nullopt) {
        const auto family = modern::theme::CurrentAppearance().family;
        if (core::framebacking::UsesFo4HintBar(family)) return Fo4Hints(hints, y, anchor, gamepad, interactive);
        if (family == modern::theme::Family::Fallout76) {
            // The fo76 style's bar, centred like FO4's (align is ignored). Its metrics are 1080-line units; the row shifts
            // up 10.1 so a row at the inspect card's 673 lands on that card's bar (994.4).
            const float s = Scale();
            const int clicked = fo76::HintBar(hints, (y - 10.1F) * s, anchor < 0 ? kit::CurrentStage().w / 2 : anchor * s,
                                              fo76::theme::Hud(fo76::theme::Ink), s / 1.5F, true, interactive);
            return interactive ? clicked : -1;
        }
        const bool pad = gamepad.value_or(common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD);
        if (family == modern::theme::Family::Starfield) return StarfieldHints(hints, y, ink, interactive, anchor, align, pad);
        // FO3 / FNV write a hint as its label then the key and a parenthesis ("Accept  A)"), with no frame. Their menu font
        // (wide, thin monospace) ran the Pip-Boy's row across the screen and was lost over a bright world. So the row uses
        // FO4's hint-bar face (condensed bold) a little under FO4's hint size, over a tight dark drop shadow, with a little
        // tracking to keep the letters apart. The menus' softer shadow filled the gaps between condensed letters.
        const bool classic = family == modern::theme::Family::Fallout3 || family == modern::theme::Family::NewVegas;
        const float keySize = classic ? 16.0F : 13.0F, labelSize = classic ? 16.0F : 14.0F;
        const auto keyText = [&](const kit::Hint& hint) { return std::string(hint.key ? hint.key : "") + (classic ? ")" : ""); };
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
            const float key = pad && common::IsPadGlyph(hint.padButton) ? common::PadGlyphWidth(Px(9), hint.padButton) / Px(1) : measure(keySize, keyText(hint)) + 8;
            const float width = key + measure(labelSize, hint.label ? hint.label : "") + (classic ? 20.0F : 26.0F);
            widths.push_back(width);
            total += width;
        }
        const float fit = total > (kit::CurrentStage().w / Scale()) - 40 ? ((kit::CurrentStage().w / Scale()) - 40) / total : 1;
        float x = (anchor < 0 ? (kit::CurrentStage().w / Scale()) / 2 : anchor) - total * fit * (align == kit::Align::Right ? 1.0F : align == kit::Align::Center ? 0.5F : 0.0F);
        int clicked = -1;
        for (std::size_t i = 0; i < hints.size(); ++i) {
            const auto& hint = hints[i];
            const float width = widths[i] * fit;
            const auto color = Fade(ink, hint.enabled ? 1.0F : 0.35F);
            const Rect box{x, y, width - 5 * fit, 29 * fit};
            if (hint.enabled && interactive && HoverHint(box)) Box(x, y, box.width, box.height, Fade(color, 0.15F));
            const float flash = hint.flashing ? kit::HintFlash(ImGui::GetTime()) : 1;
            const auto label = std::string_view(hint.label ? hint.label : "");
            const float labelWidth = classic ? measure(labelSize * fit, label) + 8 * fit : 0;
            const float keyX = x + labelWidth;
            float keyWidth;
            if (pad && common::IsPadGlyph(hint.padButton)) {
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

    inline constexpr float kScreenHintY = 673;
    // The fo76 style's bar sits lower, at registration y 1011.5 (1080 units; text caps 1026.5-1045.5).
    inline constexpr float kFo76ScreenHintY = 1011.5F;
    // The style's one bottom hint bar, centred on the stage: kScreenHintY, or kFo76ScreenHintY in the fo76 style (its
    // bar keeps the cream ink). Returns the hint clicked, -1 none.
    inline int ScreenHints(std::span<const kit::Hint> hints, ImU32 ink, bool interactive = true, std::optional<bool> gamepad = std::nullopt) {
        if (modern::theme::CurrentAppearance().family == modern::theme::Family::Fallout76) {
            const float s = kit::CurrentStage().h / 1080.0F;
            const int clicked = fo76::HintBar(hints, kFo76ScreenHintY * s, kit::CurrentStage().w / 2, fo76::theme::Hud(fo76::theme::Ink), s, true, interactive);
            return interactive ? clicked : -1;
        }
        return Hints(hints, kScreenHintY, ink, interactive, -1, kit::Align::Center, gamepad);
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
        const auto nav = kit::ReadNav();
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
