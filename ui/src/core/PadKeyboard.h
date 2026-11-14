#pragma once
#include "fusionui/Abi.h"

#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

namespace fusionui::core {
    enum class PadKeyAction : std::uint8_t { Char, Shift, Space, Backspace, Done, Escape, Tab, Symbols, Left, Right };

    inline constexpr std::uint32_t kNoPadBadge = FUSIONUI_PAD_COUNT;

    struct PadKey {
        char normal;
        char shifted;
        char symbol;        // what the key types on the &123 layer
        PadKeyAction action;
        std::uint8_t span;  // columns out of PadKeyboard::kColumns: letters 2, function keys 3
        const char* label;  // non-Char keys
        std::uint32_t badge{kNoPadBadge};  // FUSIONUI_PAD_* that does the same thing
    };

    // On-screen keyboard for controller users. While visible it rewrites a frame's controller input
    // into the key and character events a keyboard would send to the focused text field, so every
    // ImGui text widget works without knowing about it. Pad buttons never reach ImGui meanwhile
    // (its gamepad navigation would move focus off the field), and sticks are zeroed.
    class PadKeyboard {
    public:
        enum class ShiftState : std::uint8_t { Off, Once, Locked };
        static constexpr int kColumns = 26;
        static std::span<const std::span<const PadKey>> Rows();

        // `backCancels`: the client asked for B to cancel the field (fusionui::PadKeyboardBackCancels), so B sends Escape.
        void Process(bool visible, std::vector<FUSIONUI_Event>& events, bool backCancels = false);

        [[nodiscard]] int Row() const { return row_; }
        [[nodiscard]] int Column() const { return column_; }
        [[nodiscard]] bool Shifted() const { return shift_ != ShiftState::Off; }
        [[nodiscard]] bool CapsLocked() const { return shift_ == ShiftState::Locked; }
        [[nodiscard]] bool Symbols() const { return symbols_; }
        [[nodiscard]] bool BackCancels() const { return backCancels_; }
        [[nodiscard]] const PadKey& Focused() const;
        // The character `key` types in the current layer (0 for non-Char keys).
        [[nodiscard]] char Character(const PadKey& key) const;
        [[nodiscard]] static int KeyStart(std::span<const PadKey> row, std::size_t index);

    private:
        void Move(int dx, int dy);
        void Press(const PadKey& key, std::vector<FUSIONUI_Event>& out);
        void ToggleShift();
        void Handle(std::uint32_t pad, std::vector<FUSIONUI_Event>& out);

        int row_{0};
        int column_{4};  // q
        ShiftState shift_{ShiftState::Off};
        bool symbols_{false};
        bool backCancels_{false};
        int stickX_{0};
        int stickY_{0};
        std::set<std::uint32_t> swallowed_;
    };
}
