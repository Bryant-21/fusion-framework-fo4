#pragma once

#include <cstdint>

namespace fusionfixes::havokworkers {
    // From F4SEPlugin_Load: the engine starts its physics threads once, before kGameDataReady.
    void Install(std::uint32_t wanted);
}
