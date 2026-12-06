#pragma once
// Projectile aim shared by every B21 mod that steers a shot. FusionFramework.dll owns the
// Projectile::SetOriginAndDirection detour; it is installed with the first listener. Register at load, main thread.
#include <cstdint>

namespace RE {
struct ProjectileLaunchData;
}

namespace fusionframework::projectiles {
// After the engine's aim (the gun aim, also run every frame for a held flame or beam). `aimed` is what the engine,
// or the listener before, returned; a listener returns the new answer and may change the launch data. Ascending `order`.
using AimListener = bool (*)(RE::ProjectileLaunchData& data, bool aimed);
bool AfterAim(std::int32_t order, AimListener listener);
}
