#pragma once

namespace fusionfixes::missingmasters {
    // At plugin load: the game reads its plugins long before kGameDataReady.
    void Install();
    // kGameDataReady, after the translations are loaded.
    void InstallMessage();
}
