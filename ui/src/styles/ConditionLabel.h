#pragma once
#include "kit/Localization.h"

namespace fusionui::styles {
    inline std::string ConditionLabel() {
        // The game's own abbreviation; its Korean and Simplified Chinese come from our tables.
        auto label = localization::Text("$ItemInfo_CND");
        return label.empty() || label == "$ItemInfo_CND" ? localization::Text("CND") : label;
    }
}
