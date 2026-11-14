#pragma once
#include "fusionframework/CoSave.h"

namespace fusionframework::tes::progression {
// Record 'TPRG' in FusionFramework's co-save.
fusionframework::cosave::Handler CoSave();
// kGameDataReady: event sinks and hooks (only when a ruleset registered).
void Install();
}
