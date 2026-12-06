#pragma once
#include <imgui.h>

namespace fusionui::client {
    enum class KeyCapture { Idle, Waiting, Armed };

    // Waits until every key is up so the press that started it does not bind. It owns Esc, Enter, Space and pad A/B,
    // so those neither close the menu nor press the button again. Esc or pad B cancels. Backspace or Delete unbinds
    // (vk 0). Returns true when vk changed.
    bool StepKeyCapture(KeyCapture& state, int& vk, ImGuiID owner);
}
