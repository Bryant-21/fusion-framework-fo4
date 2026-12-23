#pragma once
// Converted games' own cloud meshes: while one of a converted game's weathers is current, the sky's cloud layers are
// that game's Clouds.nif shapes (docs/clouds.md). Nothing is hooked unless a catalog in
// Data/F4SE/Plugins/FusionFramework/Clouds/ names a loaded plugin.
namespace fusionframework::clouds {
// At kGameDataReady.
void Install();
}
