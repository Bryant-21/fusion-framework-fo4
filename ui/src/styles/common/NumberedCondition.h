#pragma once
#include "styles/ConditionNumbers.h"
#include "styles/ConditionFill.h"
#include "styles/Controls.h"
#include "styles/Frames.h"

namespace fusionui::styles {
    inline bool NumberedCondition(float x, float y, float width, float value, ImU32 ink, float threshold) {
        using namespace hudDraw;
        using namespace controls;
        const auto mode = conditionNumbers.load();
        if (mode != ConditionNumbers::Off && value >= 0 && std::isfinite(value)) {
            const auto label = ConditionPercent(value);
            const float tw = TextWidth(12, label, true);
            if (tw + 10 <= width) {
                Box(x, y - 7, width, 14, Fade(ink, .16F));
                ConditionFill(kit::Canvas(), At(x + 1, y - 6), At(x + width - 1, y + 6), value,
                              threshold, Fade(ink, .58F), Fade(ink, .28F));
                const float tx = ConditionTextX(mode, x, width, tw, 5);
                Box(tx - 2, y - 7, tw + 4, 14, IM_COL32(0, 0, 0, 155));
                Text(tx, y - 7, 12, label, ink, Align::Left, true);
                return true;
            }
        }
        return false;
    }
}
