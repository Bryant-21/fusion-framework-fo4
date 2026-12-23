#pragma once
#include "fusionframework/TerrainEdits.h"

namespace fusionframework::terrain {
void Publish();
void RegisterGrassMask(GrassMask mask);
bool InPassage(const RE::hknpBody& body);
}
