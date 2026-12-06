#pragma once
// Installs nothing unless a catalog under Data/F4SE/Plugins/FusionFramework/AnimationBridge/ names a loaded plugin.
#include <F4SE/F4SE.h>

namespace bridge {
void OnMessage(F4SE::MessagingInterface::Message* message);
}
