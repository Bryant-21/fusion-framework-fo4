#pragma once
#include "fusionui/modern/AppearanceCodec.h"

#include <string_view>

namespace fusionui::screens {
    // "london" is the Fallout 4 family in London's type (fusionui/GameStyle.h SetLondonType).
    inline modern::theme::Family GameFamily(std::string_view name) {
        if (name == "london") return modern::theme::Family::Fallout4;
        const auto family = modern::appearance::ParseFamily(name);
        return family == modern::theme::Family::Modern ? modern::theme::Family::Fallout76 : family;
    }

    using FallbackLogger = void (*)(std::string_view screen, std::string_view style);
    void SetFallbackLogger(FallbackLogger logger);
}
