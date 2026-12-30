#pragma once

#include <cstdint>

namespace fusionfixes::longarchivelists {
    // At plugin load, before the game reads its INI files.
    void Install();
    // kGameDataReady: names each list the game would have cut without the fix, or that is too long even with it.
    void LogLists();
    // Characters of the longest list, and how many the game reads. 0 before the lists are known.
    std::uint32_t Longest();
    std::uint32_t Limit();
}
