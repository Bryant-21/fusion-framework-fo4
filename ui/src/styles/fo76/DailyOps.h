#pragma once
// The fo76 style's Daily Ops report, in 1920 x 1080 stage units.
#include "fusionui/screens/DailyOps.h"

namespace fusionui::fo76::dailyops {
    using screens::hud::DailyOpsReport;
    using screens::hud::Palette;
    int Draw(const DailyOpsReport& report, const Palette& palette, float alpha);
}
