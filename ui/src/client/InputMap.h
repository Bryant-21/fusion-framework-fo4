#pragma once
#include "fusionui/Abi.h"

#include <cstdint>
#include <imgui.h>

namespace fusionui::client {
    struct StickState {
        float lx{};
        float ly{};
        float rx{};
        float ry{};
        std::uint8_t ctrlMask{};
        std::uint8_t shiftMask{};
        std::uint8_t altMask{};
        std::uint8_t superMask{};
    };

    ImGuiKey KeyFromVk(std::uint32_t vk);
    ImGuiKey KeyFromPad(std::uint32_t padButton);
    // keys::Hotkey codes: Win32 virtual keys, mouse 256+, gamepad 266+.
    ImGuiKey KeyFromHotkey(int code);
    // In the current ImGui context: the key is pressed (`pressed`) or held, with exactly `modifiers` for a keyboard or mouse key.
    bool HotkeyHeld(int code, int modifiers, bool pressed, bool repeat);
    void ApplyEvents(ImGuiIO& io, const FUSIONUI_Frame& frame, StickState& sticks, float deadzone = 0.2F);
}
