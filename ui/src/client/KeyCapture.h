#pragma once
#include "core/Keybindings.h"
#include <imgui.h>

namespace fusionui::client {
    enum class KeyCapture { Idle, Waiting, Armed };

    // Waits until every key is up so the press that started it does not bind. It owns Esc, Enter, Space and pad A/B,
    // so those neither close the menu nor press the button again. Esc or pad B cancels. Backspace or Delete unbinds
    // (vk 0). Returns true when vk changed.
    bool StepKeyCapture(KeyCapture& state, int& vk, ImGuiID owner);
    /// The same for a key, mouse or gamepad button with its modifiers. A gamepad button binds on release, or as a chord
    // with a second one pressed while it is held (View + A). Left click cancels too; Backspace alone clears.
    bool StepChordCapture(KeyCapture& state, keys::Chord& chord, ImGuiID owner);
}
