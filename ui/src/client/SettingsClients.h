#pragma once
#include "fusionui/Abi.h"

#include <filesystem>
#include <string_view>

namespace fusionui {
    class Client;
}

// The settings panels of every plugin, for the settings window that lists them all. Implemented by the game host and the preview.
namespace fusionui::client {
    Client* SettingsClient(FUSIONUI_ClientId id);
    // The panel listed its settings for the search itself (SetSettingsIndex).
    bool HasSettingsIndex(FUSIONUI_ClientId id);
    // The logo file of a mod author's section; empty without one.
    std::filesystem::path SettingsSectionLogo(std::string_view category);
}
