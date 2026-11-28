#pragma once

#include <cstdint>
#include <optional>
#include <span>

namespace fusionfixes::patrol {
struct PatrolPoint {
    float x = 0.0F;
    float y = 0.0F;
    bool usable = false;  // loaded, in the actor's space and not reserved for another patrol user
};

// The engine's own measure: horizontal distance, the first point wins a tie.
inline std::optional<std::uint32_t> NearestPatrolPoint(std::span<const PatrolPoint> points, float x, float y)
{
    std::optional<std::uint32_t> best;
    float bestDistance = 0.0F;
    for (std::uint32_t i = 0; i < points.size(); ++i) {
        const auto& point = points[i];
        if (!point.usable) continue;
        const float dx = point.x - x;
        const float dy = point.y - y;
        const float distance = dx * dx + dy * dy;
        if (!best || distance < bestDistance) {
            best = i;
            bestDistance = distance;
        }
    }
    return best;
}
}
