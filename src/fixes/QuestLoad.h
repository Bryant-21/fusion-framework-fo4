#pragma once

namespace fusionfixes::questload {
    // Plugin load, before the game reads its plugins ([Fixes] bKnownQuestPlaces).
    void InstallPlaces();
    // Game data ready. Reads [Fixes] bQuestLinesOnce itself at each save load.
    void Install();
}
