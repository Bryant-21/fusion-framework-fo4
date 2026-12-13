#pragma once
#include "fusionui/Abi.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace fusionui::core {
    // `swapperShowsPad` is the game's answer while an input swapper mod redirects it, so that mod's prompt choice holds here too.
    constexpr std::uint32_t PromptDevice(std::string_view choice, std::uint32_t inUse, std::optional<bool> swapperShowsPad) {
        if (choice == "controller") return FUSIONUI_DEVICE_GAMEPAD;
        if (choice == "keyboard") return FUSIONUI_DEVICE_KEYBOARD_MOUSE;
        if (!swapperShowsPad) return inUse;
        return *swapperShowsPad ? FUSIONUI_DEVICE_GAMEPAD : FUSIONUI_DEVICE_KEYBOARD_MOUSE;
    }
}
