#pragma once

namespace fusionfixes::scene {
    // Before the renderer starts: the number of reflection cubes is read once. Only with [Fixes] bMoreReflections on.
    void InstallReflections();
    // At kGameDataReady. Always hooked: every switch is asked for again when the settings change.
    void Install();
}
