#include "core/PadKeyboard.h"

#include <cmath>

namespace fusionui::core {
    namespace {
        constexpr std::uint32_t kVkBack = 0x08, kVkTab = 0x09, kVkReturn = 0x0D, kVkEscape = 0x1B, kVkLeft = 0x25, kVkRight = 0x27;
        constexpr float kStickEdge = 0.6F;

        constexpr PadKey C(char normal, char shifted, char symbol) { return {normal, shifted, symbol, PadKeyAction::Char, 2, nullptr}; }
        constexpr PadKey F(PadKeyAction action, const char* label, std::uint32_t badge = kNoPadBadge, std::uint8_t span = 3) {
            return {0, 0, 0, action, span, label, badge};
        }

        // Layout of a console on-screen keyboard: letters with their &123 character in the corner, the function keys at
        // the row ends, each wearing the pad button that does the same thing.
        constexpr std::array kTop{F(PadKeyAction::Escape, "Esc"),
                                  C('q', 'Q', '1'), C('w', 'W', '2'), C('e', 'E', '3'), C('r', 'R', '4'), C('t', 'T', '5'),
                                  C('y', 'Y', '6'), C('u', 'U', '7'), C('i', 'I', '8'), C('o', 'O', '9'), C('p', 'P', '0'),
                                  F(PadKeyAction::Backspace, "\xE2\x8C\xAB", FUSIONUI_PAD_X)};
        constexpr std::array kHome{F(PadKeyAction::Tab, "Tab"),
                                   C('a', 'A', '@'), C('s', 'S', '#'), C('d', 'D', '$'), C('f', 'F', '%'), C('g', 'G', '&'),
                                   C('h', 'H', '*'), C('j', 'J', '-'), C('k', 'K', '+'), C('l', 'L', '('), C('\'', '"', ')'),
                                   F(PadKeyAction::Done, "\xEF\x8E\xBE", FUSIONUI_PAD_START)};
        constexpr std::array kBottom{F(PadKeyAction::Shift, "\xEF\x81\xA2", FUSIONUI_PAD_LS),
                                     C('z', 'Z', '_'), C('x', 'X', '='), C('c', 'C', '/'), C('v', 'V', '\\'), C('b', 'B', '<'),
                                     C('n', 'N', '>'), C('m', 'M', '['), C(',', ';', ']'), C('.', ':', '~'), C('?', '!', '|'),
                                     F(PadKeyAction::Shift, "\xEF\x81\xA2", FUSIONUI_PAD_RS)};
        constexpr std::array kSpace{F(PadKeyAction::Symbols, "&123", FUSIONUI_PAD_LT), F(PadKeyAction::Space, "", FUSIONUI_PAD_Y, 17),
                                    F(PadKeyAction::Left, "\xE2\x86\x90", FUSIONUI_PAD_LB), F(PadKeyAction::Right, "\xE2\x86\x92", FUSIONUI_PAD_RB)};
        constexpr std::array<std::span<const PadKey>, 4> kRows{kTop, kHome, kBottom, kSpace};

        constexpr int Width(std::span<const PadKey> row) {
            int width = 0;
            for (const auto& key : row) width += key.span;
            return width;
        }
        static_assert(Width(kTop) == PadKeyboard::kColumns && Width(kHome) == PadKeyboard::kColumns &&
                      Width(kBottom) == PadKeyboard::kColumns && Width(kSpace) == PadKeyboard::kColumns);

        std::size_t KeyAt(std::span<const PadKey> row, int column) {
            int start = 0;
            for (std::size_t i = 0; i < row.size(); ++i) {
                start += row[i].span;
                if (column < start) return i;
            }
            return row.size() - 1;
        }

        void Tap(std::uint32_t vk, std::vector<FUSIONUI_Event>& out) {
            out.push_back({FUSIONUI_EV_KEY, vk, 1u, 0.0F, 0.0F});
            out.push_back({FUSIONUI_EV_KEY, vk, 0u, 0.0F, 0.0F});
        }

        void Type(char c, std::vector<FUSIONUI_Event>& out) {
            out.push_back({FUSIONUI_EV_CHAR, static_cast<std::uint32_t>(static_cast<unsigned char>(c)), 1u, 0.0F, 0.0F});
        }

        int StickStep(float value) { return value > kStickEdge ? 1 : value < -kStickEdge ? -1 : 0; }
    }

    std::span<const std::span<const PadKey>> PadKeyboard::Rows() { return kRows; }

    int PadKeyboard::KeyStart(std::span<const PadKey> row, std::size_t index) {
        int start = 0;
        for (std::size_t i = 0; i < index; ++i) start += row[i].span;
        return start;
    }

    const PadKey& PadKeyboard::Focused() const {
        const auto row = kRows[static_cast<std::size_t>(row_)];
        return row[KeyAt(row, column_)];
    }

    char PadKeyboard::Character(const PadKey& key) const {
        if (key.action != PadKeyAction::Char) return 0;
        return symbols_ ? key.symbol : Shifted() ? key.shifted : key.normal;
    }

    void PadKeyboard::Move(int dx, int dy) {
        const int rows = static_cast<int>(kRows.size());
        // Up and down keep the column, so passing through the space bar comes back to the same letter.
        if (dy != 0) row_ = (row_ + dy + rows) % rows;
        if (dx != 0) {
            const auto row = kRows[static_cast<std::size_t>(row_)];
            const int count = static_cast<int>(row.size());
            const auto next = static_cast<std::size_t>((static_cast<int>(KeyAt(row, column_)) + dx + count) % count);
            column_ = KeyStart(row, next) + (row[next].span - 1) / 2;
        }
    }

    void PadKeyboard::ToggleShift() {
        // Like a phone keyboard: one press shifts the next letter, a second locks caps, a third lets go.
        shift_ = shift_ == ShiftState::Off ? ShiftState::Once : shift_ == ShiftState::Once ? ShiftState::Locked : ShiftState::Off;
    }

    void PadKeyboard::Press(const PadKey& key, std::vector<FUSIONUI_Event>& out) {
        switch (key.action) {
        case PadKeyAction::Char:
            Type(Character(key), out);
            if (shift_ == ShiftState::Once) shift_ = ShiftState::Off;
            break;
        case PadKeyAction::Space: Type(' ', out); break;
        case PadKeyAction::Backspace: Tap(kVkBack, out); break;
        case PadKeyAction::Done: Tap(kVkReturn, out); break;
        case PadKeyAction::Escape: Tap(kVkEscape, out); break;
        case PadKeyAction::Tab: Tap(kVkTab, out); break;
        case PadKeyAction::Left: Tap(kVkLeft, out); break;
        case PadKeyAction::Right: Tap(kVkRight, out); break;
        case PadKeyAction::Shift: ToggleShift(); break;
        case PadKeyAction::Symbols: symbols_ = !symbols_; break;
        }
    }

    void PadKeyboard::Handle(std::uint32_t pad, std::vector<FUSIONUI_Event>& out) {
        switch (pad) {
        case FUSIONUI_PAD_DPAD_UP: Move(0, -1); break;
        case FUSIONUI_PAD_DPAD_DOWN: Move(0, 1); break;
        case FUSIONUI_PAD_DPAD_LEFT: Move(-1, 0); break;
        case FUSIONUI_PAD_DPAD_RIGHT: Move(1, 0); break;
        case FUSIONUI_PAD_A: Press(Focused(), out); break;
        case FUSIONUI_PAD_X: Tap(kVkBack, out); break;
        case FUSIONUI_PAD_Y: Type(' ', out); break;
        case FUSIONUI_PAD_LT: symbols_ = !symbols_; break;
        case FUSIONUI_PAD_LS:
        case FUSIONUI_PAD_RS: ToggleShift(); break;
        case FUSIONUI_PAD_LB: Tap(kVkLeft, out); break;
        case FUSIONUI_PAD_RB: Tap(kVkRight, out); break;
        // Enter, not Escape: Escape would revert the field and throw away what was typed, unless the field asks for that.
        case FUSIONUI_PAD_B: Tap(backCancels_ ? kVkEscape : kVkReturn, out); break;
        case FUSIONUI_PAD_START: Tap(kVkReturn, out); break;
        default: break;
        }
    }

    void PadKeyboard::Process(bool visible, std::vector<FUSIONUI_Event>& events, bool backCancels) {
        backCancels_ = backCancels;
        std::vector<FUSIONUI_Event> out;
        out.reserve(events.size());
        for (const auto& e : events) {
            if (e.type == FUSIONUI_EV_PAD_BUTTON) {
                // A button that was down before the keyboard appeared (the A that focused the field)
                // still releases into ImGui, so ImGui never sees it stuck down.
                if (!e.down) {
                    if (swallowed_.erase(e.code) == 0) out.push_back(e);
                } else if (!visible) {
                    out.push_back(e);
                } else if (swallowed_.insert(e.code).second) {
                    Handle(e.code, out);
                }
                continue;
            }
            if (e.type == FUSIONUI_EV_PAD_STICK && visible) {
                if (e.code == FUSIONUI_STICK_LEFT) {
                    const int x = StickStep(e.x), y = StickStep(e.y);
                    if (x != 0 && x != stickX_) Move(x, 0);
                    if (y != 0 && y != stickY_) Move(0, -y);
                    stickX_ = x;
                    stickY_ = y;
                }
                out.push_back({e.type, e.code, 0u, 0.0F, 0.0F});
                continue;
            }
            out.push_back(e);
        }
        if (!visible) stickX_ = stickY_ = 0;
        events.swap(out);
    }
}
