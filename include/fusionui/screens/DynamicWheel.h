#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace fusionui::screens::radial {
    inline constexpr float tau = 2.F * std::numbers::pi_v<float>;

    // The first sector is centred at twelve o'clock. Screen y increases downwards.
    inline int Sector(float x, float y, float deadZone, int count) {
        if (count < 2 || !std::isfinite(x) || !std::isfinite(y) || x*x + y*y <= deadZone*deadZone) return -1;
        const float turns = std::atan2(x, -y) / tau;
        return (static_cast<int>(std::floor(turns * count + .5F)) + count) % count;
    }

    inline int Step(int slot, int delta, int count) {
        return count > 0 ? ((slot + delta) % count + count) % count : -1;
    }

    inline float Angle(int i, int count) {
        return tau * i / count - tau / 4;
    }
}
