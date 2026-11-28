#pragma once
#include <imgui.h>

namespace fusionui::client {
    enum class KeyCapture { Idle, Waiting, Armed };

    // One frame of a hotkey button that is listening. It waits until every key is up, so the press that started
    // it does not bind, and it owns Esc, Enter, Space and pad A/B, so those neither close the menu nor press the
    // button again. Esc or pad B cancels, Backspace or Delete unbinds (vk 0), any other keyboard key binds its
    // virtual-key code. True when vk changed.
    bool StepKeyCapture(KeyCapture& state, int& vk, ImGuiID owner);
}
