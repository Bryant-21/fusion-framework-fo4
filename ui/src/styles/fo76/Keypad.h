#pragma once
// The fo76 style's keypad menu drawn natively: the 4 x 3 selector frames over the 3D keypad the camera zooms to.
// With no keypad model on screen the keys, title, code readout and hint bar are drawn under the frames at their
// 16:9 positions. Draw inside fo4::BeginMenu(id, dim, kFo76Stage).
#include "fusionui/fo76/Theme.h"
#include "core/Keypad.h"

#include "fusionui/screens/Keypad.h"

namespace fusionui::fo76 {
    using fusionui::screens::KeypadModel;
    using fusionui::screens::KeypadOutcome;
    KeypadOutcome Keypad(KeypadModel& model);
}
