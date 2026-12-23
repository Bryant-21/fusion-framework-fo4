#pragma once
#include "Rules.h"

namespace fusionframework::weather {
// At F4SEPlugin_Load: offers the API. Nothing is hooked, compiled or drawn until a mod asks for weather.
void Publish();
// Takes [Weather] as the file has it now.
Settings ReadSettings();
void RegisterPage();
}
