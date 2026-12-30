#pragma once

namespace fusionfixes::previsguard {
    // Always hooked: the keys of [Precombines] are asked each time the game reads a cell or wants to drop its bake.
    void Install();
    // At kGameDataReady: reads the plugins ahead when bKeepPrevis is on, so no cell load waits for it.
    void ReadAhead();
}
