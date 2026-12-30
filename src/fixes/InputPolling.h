#pragma once

namespace fusionfixes::inputpolling {
    // [Fixes] bPadSearch and bKeyTaps. Installed even when both are off: its poll applies changed settings, bSoundDelay
    // among them, while the game runs.
    void Install();
}
