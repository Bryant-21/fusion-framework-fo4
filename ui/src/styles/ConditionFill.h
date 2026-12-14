#pragma once
#include <algorithm>
#include <imgui.h>

namespace fusionui::styles {
    inline void ConditionFill(ImDrawList* dl, ImVec2 a, ImVec2 b, float value, float t, ImU32 ink, ImU32 dim) {
        const float w = b.x - a.x, h = b.y - a.y;
        if (value <= 0 || w <= 0 || h <= 0) return;
        if (value > 1) {
            dl->AddRectFilled(a, b, dim);
            dl->AddRectFilled({b.x - w * std::min(1.F, value - 1), a.y + h * .3F}, {b.x, b.y - h * .3F}, ink);
            return;
        }
        const float x = a.x + w * t, end = a.x + w * value;
        const float d = std::min({h * .3F, (x - a.x) * .9F, (b.x - x) * .9F});
        if (!(d > 0 && end > x - d)) {
            dl->AddRectFilled(a, {end, b.y}, ink);
            return;
        }
        const ImVec2 points[]{a, {x-d,a.y}, {x,a.y+d}, {x+d,a.y}, {b.x,a.y}, b,
                              {x+d,b.y}, {x,b.y-d}, {x-d,b.y}, {a.x,b.y}};
        dl->PushClipRect(a, {end, b.y}, true);
        dl->AddConcavePolyFilled(points, 10, ink);
        dl->PopClipRect();
    }
}
