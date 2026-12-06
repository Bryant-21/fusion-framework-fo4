#pragma once

#include <array>
#include <format>
#include <string>
#include <string_view>
#include <vector>

// UI text in the chosen language. The UI code also builds into the desktop preview, which has no game: the DLL
// installs a Host at plugin load (fusionframework::translations underneath), and without one text stays English.
namespace fusionui::localization {
    struct Host {
        std::string (*text)(std::string_view english);
        std::vector<std::string> (*languages)();
        std::string (*chosen)();
        void (*choose)(std::string_view language);
        std::string (*active)();
    };
    void Install(const Host& host);
    const Host* Installed();

    // Collected by `modkit mod translate-ui` only when `english` is a string literal.
    std::string Text(std::string_view english);

    // A translated std::format pattern; one whose {} fields do not fit falls back to the English pattern
    // instead of throwing mid-frame.
    template <class... Args>
    std::string Format(std::string_view english, const Args&... args)
    {
        try {
            return std::vformat(Text(english), std::make_format_args(args...));
        } catch (const std::format_error&) {
            return std::vformat(english, std::make_format_args(args...));
        }
    }

    // FusionUI-CJK-{SC,TC,JP}[-Bold].ttf in merge order: the active language's script first, so the Han characters
    // Chinese and Japanese share take its shapes. Read when the fonts are built (a switch shows on the next launch).
    std::array<std::string, 3> CjkFonts(bool bold);

    std::string NativeName(std::string_view code);
}
