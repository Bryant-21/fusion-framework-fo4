#pragma once

namespace fusionfixes::loadingwait {
    // [Fixes] bLoadingWait. Installed even when off: it logs how long the game waits, and the switch acts at the next wait.
    void Install();
}
