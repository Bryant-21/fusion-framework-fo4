#pragma once
#include "fusionui/fo4/Style.h"

#include <span>
#include <string>

namespace fusionui::screens {
    struct ButtonHint {
        std::string key;    // keyboard caption with its ")": "Space)", "Q)"
        std::string label;  // drawn upper case
        bool enabled = true;
        std::uint32_t padButton = common::kNoPad;  // FUSIONUI_PAD_*: its glyph replaces `key` while a pad is active
    };
}
