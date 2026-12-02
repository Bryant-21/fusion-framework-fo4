#pragma once

#include "fusionframework/Translations.h"

namespace fusionui::localization {
    inline std::string Text(std::string_view english)
    {
        return fusionframework::translations::Text(english);
    }
}
