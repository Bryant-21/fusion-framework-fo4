#pragma once
// Full-resolution land and grass from a worldspace's Data/Terrain/<Worldspace>.btd4 (docs/dense-land.md).
namespace fusionframework::denseland {
// At kGameDataReady: every plugin has loaded, Fusion Shaders' land hooks (kPostPostLoad) are in, and no cell has.
void Install();
// Install hooked TESObjectLAND::CreateGeometry.
bool LandHooked();
}
