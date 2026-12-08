#pragma once

#include "kit/Localization.h"

#include <array>
#include <string>

namespace fusionui::localization {
    // Internal font merge list. Keep the public CjkFonts ABI (array of three) unchanged.
    // KR is first only for Korean; otherwise preserve the original CJK priority.
    static inline std::array<std::string, 4> CjkFontFiles(bool bold)
    {
        const auto existing = CjkFonts(bold);
        const auto* host = Installed();
        const bool korean = host && host->active && host->active() == "ko";
        const std::string kr = bold ? "FusionUI-CJK-KR-Bold.otf" : "FusionUI-CJK-KR.otf";
        if (korean) return {kr, existing[0], existing[1], existing[2]};
        return {existing[0], existing[1], existing[2], kr};
    }
}
