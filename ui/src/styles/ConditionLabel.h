#pragma once
#include "kit/Localization.h"

namespace fusionui::styles {
    inline std::string ConditionLabel() {
        auto label = localization::Text("$ItemInfo_CND");
        return label.empty() || label == "$ItemInfo_CND" ? "CND" : label;
    }
}
