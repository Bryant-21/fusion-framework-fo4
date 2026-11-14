#pragma once
// Shared Elder Scrolls runtime (resources, progression, weapon/shield selection), moved from B21_TES. Each part
// installs its hooks only once something needs it: a consumer registered rules or resource pools, or a loaded
// plugin carries converted shield keywords.

#include <F4SE/F4SE.h>

namespace fusionframework::tes {
// Plugin load: the resource API answers from here on. Papyrus reaches progression through Fusion Papyrus
// (Fusion:Skyrim.IncrementSkill), not a framework script.
void Init();
void OnMessage(F4SE::MessagingInterface::Message* message);
}
