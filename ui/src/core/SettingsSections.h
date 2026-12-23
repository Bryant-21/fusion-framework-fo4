#pragma once
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core {
    // A mod author's own heading in MOD SETTINGS: Data/F4SE/Plugins/FusionUI/Sections/<anything>.toml.
    struct SettingsSection {
        std::string name;                 // what C++ mods pass as settingsCategory
        std::filesystem::path logo;       // empty without one
        std::vector<std::string> panels;  // client names of the pages to move here
    };

    // In file name order; files with the same section name add up. A bad file is logged and skipped.
    std::vector<SettingsSection> ReadSettingsSections(const std::filesystem::path& dir);

    // A category of our own mods: no section file may take its name or move its pages.
    bool IsOwnCategory(std::string_view category);
    bool EqualsFolded(std::string_view a, std::string_view b);
}
