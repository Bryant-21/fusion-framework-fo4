#pragma once

#include <algorithm>
#include <cstdint>

namespace fusionfixes::havokworkers {
    inline constexpr std::uint32_t kStock = 4;
    // The engine has worker numbers and physics stacks for six.
    inline constexpr std::uint32_t kMost = 6;

    // `queueThreads` is iNumThreads:HAVOK: the job queue is built for that many, the stepping thread among them. Two cores
    // stay free for the main and render threads.
    constexpr std::uint32_t Workers(std::uint32_t wanted, std::int32_t queueThreads, std::uint32_t physicalCores)
    {
        const std::int64_t room = std::min<std::int64_t>({ kMost, std::int64_t{ queueThreads } - 1, std::int64_t{ physicalCores } - 2 });
        return room <= kStock ? kStock : std::clamp(wanted, kStock, static_cast<std::uint32_t>(room));
    }
}
