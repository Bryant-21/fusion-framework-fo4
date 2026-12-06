#pragma once
#include "fusionui/modern/Theme.h"

namespace fusionui::core::styles {
    inline float FontEm(modern::theme::Family family, bool bold) {
        using modern::theme::Family;
        switch (family) {
        case Family::Fallout3:
        case Family::NewVegas: return 1127.0F / 1000;
        case Family::Skyrim: return 1445.0F / 1000;
        case Family::Starfield: return bold ? 1300.0F / 1000 : 1200.0F / 1000;
        default: return 2400.0F / 2048;
        }
    }
    // The london style's faces load at Roboto Condensed's em (ImFontConfig::ExtraSizeScale is their (ascent - descent) / em
    // over Roboto Condensed's), so every Fallout 4 em above and in the fo4 kit applies to them too.
    inline constexpr float kRailwayScale = 1272.0F / 1000 / (2400.0F / 2048);
    inline constexpr float kCabinBoldScale = 2430.0F / 2000 / (2400.0F / 2048);
}
