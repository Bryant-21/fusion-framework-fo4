#pragma once
// Plays source FNV/FO3/Skyrim/Oblivion clips on graphless converted creatures and springs converted beast tails,
// moved from B21_AnimationBridge (docs/animation-bridge.md). Installs nothing unless a catalog under
// Data/F4SE/Plugins/FusionFramework/AnimationBridge/ names a loaded plugin.
#include <F4SE/F4SE.h>

namespace bridge {
void OnMessage(F4SE::MessagingInterface::Message* message);
}
