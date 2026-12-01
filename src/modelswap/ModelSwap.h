#pragma once
// Model swaps: while a catalogued skin OMOD is attached, a weapon's or armor's meshes load the skin's replacements.
// Nothing is hooked unless a catalog in Data/F4SE/Plugins/FusionFramework/ModelSwaps/ names a loaded plugin.
namespace fusionframework::modelswap {
// At kGameDataReady.
void Install();
// At kPostLoadGame after a successful load.
void OnGameLoaded();
}
