#pragma once

#include <algorithm>
#include <cmath>

namespace fusionfixes::flightdetail {
// Game units: 70 to a metre.
inline constexpr float kUp = 2800, kDown = 1400, kMoving = 550, kJump = 4096;
// The game's own split distance is 1.5: at 3 every level of the far land reaches twice as far.
inline constexpr float kSplit = 3;
inline constexpr float kBlocks = 1.5F;

// How much of the extra detail the far land has: in steps, because every step loads the next ring of tiles.
struct Raise {
    static constexpr int kSteps = 6;
    static constexpr float kStepSeconds = 0.5F;
    // Both need their time to pass: a hop over a hill is no landing, and a new land first loads its own tiles.
    // shortcut: the first tiles are given 10 s, ask the terrain manager if they ever take longer
    static constexpr float kArrivalSeconds = 10, kLandingSeconds = 2;

    int steps = 0;
    float arrived = 0, low = 0, step = 0;

    void Update(float height, float speed, float seconds)
    {
        arrived += seconds;
        step += seconds;
        low = height < kDown ? low + seconds : 0;
        const bool up = height > kUp && speed > kMoving && arrived >= kArrivalSeconds;
        if (step < kStepSeconds || (!up && low < kLandingSeconds)) return;
        step = 0;
        steps = std::clamp(steps + (up ? 1 : -1), 0, kSteps);
    }

    float Share() const { return static_cast<float>(steps) / kSteps; }
};

// Never below what the player or another mod has set.
inline float Split(float own, float share) { return std::max(own, std::lerp(own, kSplit, share)); }
// The game keeps its block distances squared.
inline float BlockDistance(float ownSquared, float share)
{
    const float factor = std::lerp(1.0F, kBlocks, share);
    return ownSquared * factor * factor;
}
}
