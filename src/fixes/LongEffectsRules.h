#pragma once

#include <cmath>

namespace fusionfixes::longeffects {
    // The game checks an effect's conditions when the frame carries its age into the next second. The age is a 32-bit number, and
    // from 36 hours on (at 144 frames per second; 73 at 120, 146 at 60) adding a frame no longer changes it. Nine hours is before that.
    inline constexpr float kOldSeconds = 32768.0F;

    inline bool Old(float a_age) { return a_age >= kOldSeconds; }

    // The effect's own seconds since the last check. They start as whatever the unused bytes held.
    inline bool CheckDue(float& a_timer, float a_delta, float a_interval)
    {
        const float interval = a_interval != 0.0F ? std::abs(a_interval) : 1.0F;
        const float next = a_timer + a_delta;
        const bool running = a_timer >= 0.0F && a_timer < interval && next < interval;
        a_timer = running ? next : 0.0F;
        return !running;
    }
}
