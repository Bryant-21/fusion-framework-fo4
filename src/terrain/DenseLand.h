#pragma once
// Dense land: a worldspace with a Data/Terrain/<Worldspace>.btd4 file draws its land from the file's 129x129 heights and
// texture weights a cell and takes its grass from the file, through Fallout 4's own land and grass shaders
// (docs/dense-land.md). [DenseLand] bEnabled off, no file, or Fusion Shaders drawing dense land itself: nothing is hooked.
namespace fusionframework::denseland {
// At kGameDataReady: every plugin has loaded, Fusion Shaders' land hooks (kPostPostLoad) are in, and no cell has.
void Install();
}
