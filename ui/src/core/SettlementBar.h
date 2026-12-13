#pragma once
#include <algorithm>

namespace fusionui::core::camp {
    // A settlement's budget and ratings between the side panels: side by side when they fit, else the budget over the
    // ratings, shrunk to the room.
    struct SettlementBar {
        bool stacked;
        float scale, budgetX, ratingsX;
    };

    inline SettlementBar PlaceSettlementBar(float budget, float ratings, float gap, float left, float right, float center) {
        const auto start = [&](float width) { return std::max(left, std::min(center - width / 2, right - width)); };
        if (const float row = budget + gap + ratings; row <= right - left) {
            const float x = start(row);
            return {false, 1.0F, x, x + budget + gap};
        }
        const float widest = std::max(budget, ratings), scale = std::min(1.0F, (right - left) / widest), x = start(widest * scale);
        return {true, scale, x + (widest - budget) * scale / 2, x + (widest - ratings) * scale / 2};
    }
}
