#pragma once
#include "core/PadKeyboard.h"

namespace fusionui::client {
    // Never creates a window, so it cannot take focus from the text field it types into.
    void DrawPadKeyboard(const core::PadKeyboard& keyboard, float scale);
}
