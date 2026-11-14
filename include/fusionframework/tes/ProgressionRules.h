#pragma once

#include <cmath>
#include <cstdint>

namespace fusionframework::tes::rules {
struct Advance {
    float experience{};
    std::uint32_t levels{};
};

// Experience pooled at `level` plus `gained`, spent on whole levels while threshold(level) > 0; the remainder
// carries over. At a cap (threshold <= 0) experience keeps pooling. Bounded so a bad threshold cannot spin.
template <class Threshold>
Advance AddExperience(float experience, float level, float gained, Threshold threshold, std::uint32_t maxLevels = 1000)
{
    Advance result{experience + (std::isfinite(gained) && gained > 0.0F ? gained : 0.0F), 0};
    for (; result.levels < maxLevels; ++result.levels) {
        const float needed = threshold(level + static_cast<float>(result.levels));
        if (!(needed > 0.0F) || result.experience < needed) break;
        result.experience -= needed;
    }
    return result;
}
}
