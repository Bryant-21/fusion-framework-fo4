#pragma once

namespace fusionfixes::memorylog {
    // [Fixes] devMemoryLog: how full the game's own caches are, every ten seconds. Only reads, and only while the switch is on.
    void Install();
    // Adds a line at once, with what is happening. Game thread only.
    void Note(const char* a_moment);
}
