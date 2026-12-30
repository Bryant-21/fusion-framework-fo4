#pragma once

namespace fusionfixes::cellsearch {
    void Install();
    // When the game reads all plugins again: other files and worlds can then have the addresses of the old ones.
    void Forget();
    void LogTotals();
}
