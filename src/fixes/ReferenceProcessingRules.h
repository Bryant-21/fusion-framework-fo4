#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace fusionfixes::streaming {
struct RetryPass {
    void* manager;
    std::array<void*, 64> tasks;
    std::size_t count{};

    bool Defer(void* owner, void* task)
    {
        if (owner != manager || count == tasks.size()) return false;
        tasks[count++] = task;
        return true;
    }
};

struct FrameBudget {
    std::int64_t start{};
    int steady{};
    float adjustment{};

    void Observe(double frameMs, double workMs)
    {
        // Present may include the frame limiter. Only use spare time after seeing a stable 60 Hz cadence.
        if (frameMs < 15.0 || frameMs > 18.5 || workMs <= 0 || workMs > frameMs) {
            adjustment = steady == 3 && frameMs > 18.5 && frameMs < 35.0 ? -1.0F : 0.0F;
            steady = 0;
            return;
        }
        steady = std::min(steady + 1, 3);
        adjustment = steady == 3 ? static_cast<float>(std::clamp(1000.0 / 60 - workMs - 2.0, -1.0, 1.0)) : 0.0F;
    }

    double Extra(double elapsedMs) const
    {
        if (elapsedMs < 0 || elapsedMs > 18.5 || adjustment == 0) return 0;
        // Keep two milliseconds in reserve after the stock five-millisecond slice.
        return std::clamp(1000.0 / 60 - elapsedMs - 7.0, -1.0, static_cast<double>(adjustment));
    }
};
}
