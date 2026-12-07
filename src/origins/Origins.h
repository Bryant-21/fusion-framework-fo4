#pragma once
#include "fusionframework/CoSave.h"
#include "fusionframework/Origins.h"

namespace fusionframework::origins {
cosave::Handler CoSave();
// At kGameDataReady.
void Install();
// At kNewGame, and at kPostLoadGame after a load that worked.
void OnGameLoaded();
}
