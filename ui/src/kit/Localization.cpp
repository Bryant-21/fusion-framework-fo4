#include "kit/Localization.h"

#include <array>
#include <utility>

namespace fusionui::localization {
    namespace {
        Host installed{};
    }

    void Install(const Host& host) { installed = host; }

    const Host* Installed() { return installed.text ? &installed : nullptr; }

    std::string Text(std::string_view english) { return installed.text ? installed.text(english) : std::string{english}; }

    std::array<std::string, 3> CjkFonts(bool bold)
    {
        const auto language = installed.active ? installed.active() : std::string{};
        std::array<std::string, 3> scripts{"SC", "TC", "JP"};
        if (language == "cn") std::swap(scripts[0], scripts[1]);
        if (language == "ja") std::swap(scripts[0], scripts[2]);
        for (auto& script : scripts) script = "FusionUI-CJK-" + script + (bold ? "-Bold.ttf" : ".ttf");
        return scripts;
    }

    std::string NativeName(std::string_view code)
    {
        // Fallout 4's sLanguage codes ("cn" is Traditional Chinese) plus community tables.
        static constexpr std::array<std::pair<std::string_view, std::string_view>, 13> names{{
            {"en", "English"}, {"de", "Deutsch"}, {"fr", "Français"}, {"it", "Italiano"}, {"es", "Español"},
            {"esmx", "Español (México)"}, {"pl", "Polski"}, {"ptbr", "Português (Brasil)"}, {"ru", "Русский"},
            {"ja", "日本語"}, {"cn", "繁體中文"}, {"zhhans", "简体中文"}, {"ko", "한국어"},
        }};
        for (const auto& [key, name] : names)
            if (key == code) return std::string{name};
        return std::string{code};
    }
}
