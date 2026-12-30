#pragma once

#include <algorithm>
#include <cstdint>

namespace fusionfixes {
    struct FrameTimes {
        std::uint32_t frames = 0;
        std::uint32_t slow = 0;
        double average = 0;

        void Add(double a_milliseconds)
        {
            // A load, or the game in the background.
            if (a_milliseconds > 1000.0)
                return;
            constexpr std::uint32_t kSettled = 100;
            if (frames >= kSettled && a_milliseconds > 2.0 * average)
                ++slow;
            ++frames;
            average += (a_milliseconds - average) / std::min(frames, kSettled);
        }
    };
}
