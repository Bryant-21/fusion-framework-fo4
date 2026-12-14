#pragma once
#include "fusionui/screens/Wheel.h"

namespace fusionui::screens::wheel {
    using Thresholds = std::array<float, core::wheel::kSlots>;
    void Draw(const Model& model, float alpha, const Thresholds& thresholds);
}
