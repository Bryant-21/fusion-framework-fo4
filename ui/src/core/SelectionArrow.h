#pragma once
// FO4's selected-row arrow (ContainerMenu.swf shape 1, placed at 0.766 x 0.654): the bar's arrow point is 8.5 deep, and the
// detached chevron stands 3.69 beyond it as a band 3.81 wide (measured along the row) whose arms run 8.41 back.
// The chevron is drawn as one mitred stroke down the band's centre line, so it stays an open "<" at any size.
#include <array>
#include <cmath>

namespace fusionui::core::selection {
    inline constexpr float kPoint = 8.5F, kGap = 3.69F, kBand = 3.81F, kArm = 8.41F;
    struct Point { float x, y; };
    struct Chevron { std::array<Point, 3> points; float thickness; };

    // `edge` is the bar's end, `dir` +1 when the arrow points right and -1 when left; top and bottom bound the row.
    inline Chevron ChevronStroke(float edge, float dir, float top, float bottom) {
        const float mid = (top + bottom) / 2, half = (bottom - top) / 2;
        const float tip = edge + dir * (kPoint + kGap + kBand / 2), back = tip - dir * kArm;
        // The band's width along the row, turned into the stroke's width across the arm.
        const float thickness = kBand * half / std::hypot(kArm, half);
        // A butt cap sticks out of the row by half the stroke times the arm's slope; pull the ends in by that much.
        const float inset = thickness / 2 * kArm / std::hypot(kArm, half);
        return {{{{back, top + inset}, {tip, mid}, {back, bottom - inset}}}, thickness};
    }
}
