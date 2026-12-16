#include "core/HudElements.h"
#include "fusionframework/Translations.h"
#include "fusionui/fo4/HudGame.h"
#include "game/HudElementMove.h"

extern "C" const FUSIONUI_HudElementsApi* FUSIONUI_HudElements()
{
    namespace elements = fusionui::core::hudelements;
    static const auto* api = [] {
        elements::Install({.hudVisible = [] { return fusionui::fo4::hud::Visible(); },
                           .translate = [](std::string_view key) { return fusionframework::translations::Text(key, key); },
                           .move = &fusionui::game::hudmove::Open});
        return elements::Api();
    }();
    return api;
}
