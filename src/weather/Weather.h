#pragma once
#include "Rules.h"

namespace RE { class NiPoint3; }

namespace fusionframework::weather {
// At F4SEPlugin_Load: offers the API. Nothing is hooked, compiled or drawn until a mod asks for weather.
void Publish();
// Takes [Weather] as the file has it now.
Settings ReadSettings();
void RegisterPage();
// With precomputed visibility the rain mask draws only what the game's query finds along the rain, and the game skips that when
// it is dry. True while the effects need it; sets the way it falls and how far to look.
bool AskForRain(RE::NiPoint3& direction, float& distance);
}
