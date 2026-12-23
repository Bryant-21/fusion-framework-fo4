#pragma once
#include "fusionframework/LightLOD.h"

namespace fusionframework::lightlod {
// At plugin load.
void Publish();
// kPreLoadGame / kNewGame: lamps go back to what the plugins say until the game answers for them again.
void ForgetLiveState();
// A renderer draws the lamps with settings of its own; FusionFramework.toml's do not count.
bool Attached();
// The [LightLOD] section changed.
void ReadSettings();
}
