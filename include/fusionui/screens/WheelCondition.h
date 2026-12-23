#pragma once
#include "fusionui/fo4/Style.h"
#include "fusionui/screens/Wheel.h"

#include <span>

namespace fusionui::screens::wheel {
    // Each slot's condition bar notch, as in ConditionCards.h. Beside Model, whose layout older plugins share.
    using Thresholds = std::array<float, core::wheel::kSlots>;
    void Draw(const Model& model, float alpha, const Thresholds& thresholds);
    // `extra`: the caller's own buttons, after the bar's; their labels are drawn as given (already translated).
    void Draw(const Model& model, float alpha, const Thresholds& thresholds, std::span<const fo4::Hint> extra);
    // A pair slot's second item (its art drawn below the first): its condition (< 0 none) and notch. The centre shows
    // two bars, the slot's own above the art and this one below it.
    struct LowerMeter {
        float condition = -1.0F;
        float threshold = 0.0F;
    };
    using LowerMeters = std::array<LowerMeter, core::wheel::kSlots>;
    void Draw(const Model& model, float alpha, const Thresholds& thresholds, std::span<const fo4::Hint> extra, const LowerMeters& lower);
}
