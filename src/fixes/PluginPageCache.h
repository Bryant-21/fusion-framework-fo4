#pragma once

#include <string>

namespace fusionfixes::pluginpages {
    // From F4SEPlugin_Load: Main::StartUp creates the cache with the setting's value.
    void Install();
    // How much of the cache holds plugin data. Game thread only: a reset to the main menu replaces the cache there.
    std::string Use();
}
