#pragma once
#include "fusionui/Abi.h"

#include <cstdint>
#include <optional>
#include <set>
#include <vector>

namespace fusionui::core {
    enum class RawDevice : std::uint8_t { Keyboard, Mouse, Gamepad, Other };
    enum class RawKind : std::uint8_t { Button, Thumbstick, Character, MouseMove };

    // Engine-neutral copy of one game InputEvent; game/InputCapture.cpp fills it.
    struct RawInput {
        RawKind kind{};
        RawDevice device{};
        std::uint32_t idCode{};  // Keyboard ButtonEvent codes are already Win32 virtual keys.
        float value{};
        float heldSeconds{};
        float x{};
        float y{};
        std::uint32_t character{};
    };

    std::optional<std::uint32_t> PadButtonFromGameCode(std::uint32_t idCode);

    class InputTranslator {
    public:
        void Feed(const RawInput& in, std::vector<FUSIONUI_Event>& out);
        // Only follows the active device: input the game keeps (no FusionUI modal) still switches the glyphs.
        void Observe(const RawInput& in);
        void ReleaseAll(std::vector<FUSIONUI_Event>& out);
        [[nodiscard]] std::uint32_t ActiveDevice() const { return device_; }
        // Seconds on a steady clock; tests replace it.
        static double SteadySeconds();
        double (*clock)() = SteadySeconds;

    private:
        void Edge(std::set<std::uint32_t>& held, std::uint32_t type, std::uint32_t code, bool down, float analog,
                  std::vector<FUSIONUI_Event>& out);

        std::uint32_t device_{FUSIONUI_DEVICE_KEYBOARD_MOUSE};
        float travel_{};  // mouse travel since travelStart_, while the pad is the device
        double travelStart_{};
        std::set<std::uint32_t> keys_, mouse_, pad_;
    };
}
