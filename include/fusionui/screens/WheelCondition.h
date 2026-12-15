#pragma once
#include "fusionui/screens/Wheel.h"

namespace fusionui::screens::wheel {
    // Each slot's condition bar notch, as in ConditionCards.h. Beside Model, whose layout older plugins share.
    using Thresholds = std::array<float, core::wheel::kSlots>;
    void Draw(const Model& model, float alpha, const Thresholds& thresholds);
}
