#pragma once
#include <cmath>

namespace fusionui::core {
    // FO76's movies put edge pieces a fraction of a unit off the edge (Favorites' tab at x 0.8, its corner shade at 0.9),
    // which Scaleform hides by snapping to whole pixels. ImGui does not, and its anti-aliased fill fades the last half
    // pixel, so such a piece left 1-2 uncovered pixels at the screen edge. A point within `snap` pixels of an edge is on it.
    constexpr float SnapToEdge(float pixel, float extent, float snap) {
        if (pixel > -snap && pixel < snap) return 0.0F;
        if (pixel > extent - snap && pixel < extent + snap) return extent;
        return pixel;
    }
}
