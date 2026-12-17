#pragma once

#include <cstdint>

namespace fusionfixes::streaming {
struct BufferWake {
    void* event{};
    std::uint64_t generation{};

    bool Covers(void* next, std::uint64_t current) const
    {
        return current && next && event == next && generation == current;
    }

    void Record(void* sent, std::uint64_t beforeSignal, bool success)
    {
        event = success ? sent : nullptr;
        generation = beforeSignal;
    }
};
}
