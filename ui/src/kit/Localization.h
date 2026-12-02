#pragma once

#include "fusionframework/Translations.h"
#include "kit/GeneratedTranslations.h"

#include <atomic>
#include <algorithm>
#include <string>

namespace fusionui::localization {
    enum class Language : int { Auto, English, SimplifiedChinese };

    inline std::atomic<Language>& SelectedLanguage()
    {
        static std::atomic<Language> language{Language::Auto};
        return language;
    }

    inline void SetLanguage(Language language) { SelectedLanguage().store(language, std::memory_order_relaxed); }
    inline Language GetLanguage() { return SelectedLanguage().load(std::memory_order_relaxed); }

    inline std::string Text(std::string_view english)
    {
        switch (GetLanguage()) {
        case Language::English:
            return std::string{english};
        case Language::SimplifiedChinese:
            if (const auto found = std::ranges::find_if(generated::SimplifiedChinese,
                    [english](const auto& entry) { return entry.first == english; }); found != generated::SimplifiedChinese.end())
                return std::string{found->second};
            return std::string{english};
        case Language::Auto:
        default:
            return fusionframework::translations::Text(english);
        }
    }
}
