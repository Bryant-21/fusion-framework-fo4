#pragma once

#include <cstdint>
#include <optional>

namespace fusionfixes::animationsets {
    // Before the first body loads.
    void Install();

    struct Use {
        std::uint32_t sets;
        // Sets share numbers when all are in use, so the limit does no harm.
        bool share;
    };
    std::optional<Use> InUse();
}
