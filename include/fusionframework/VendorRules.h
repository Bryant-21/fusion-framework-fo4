#pragma once
#include <cstdint>
#include <unordered_map>

namespace fusionframework::vendors {
// The day reset each vendor chest was last stocked for (form id → lastDayReset).
class Restocks {
public:
    // True once per chest and reset: the first update after the vendor's stock reset.
    bool Begin(std::uint32_t chest, std::uint32_t reset)
    {
        const auto previous = resets.find(chest);
        if (!chest || (previous != resets.end() && previous->second == reset)) return false;
        resets[chest] = reset;
        return true;
    }
    std::unordered_map<std::uint32_t, std::uint32_t> resets;
};
}
