#pragma once

#include <cstdint>

// Counts the game's reference handles and the references to the player, and warns before either limit is reached: the
// game itself says nothing (docs/status/handle-pool.md).
namespace fusionfixes::handlepool {
    // kPostLoadGame / kNewGame.
    void OnGameLoaded();
    // For the Engine Fixes page: the last count, 0 before the first one.
    std::uint32_t Used();
    std::uint32_t PlayerReferences();
    // Something else, such as Addictol's bRefExtended, has changed how the game packs handles, so nothing is counted.
    bool LayoutChanged();
}
