#pragma once
// World load screens: a converted game shows its own load screens in its own worlds and none elsewhere
// (docs/load-screens.md). Nothing is hooked unless a catalog in Data/F4SE/Plugins/FusionFramework/LoadScreens/ names
// a loaded plugin with load screens, or a game's screens are switched off.
namespace fusionframework::loadscreens {
// At kGameDataReady.
void Install();
}
