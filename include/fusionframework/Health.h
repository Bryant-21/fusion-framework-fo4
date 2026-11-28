#pragma once
// Auto-calculated NPC health (Fusion Fixes AutoCalcHealth, docs/fixes/autocalc-health.md). FO4 stores it in 16 bits,
// so an auto-calc NPC above 32767 health spawns with a wrapped negative value; FusionFramework writes the true total
// into the actor's Health on load. A mod that sets some actors' health itself registers an owner at kGameDataReady,
// main thread.
#include <cstdint>

namespace RE {
class Actor;
}

namespace fusionframework::health {
// Called for every actor the fix sees, before it corrects anything; true when the mod set this actor's health
// itself, which leaves the actor to it. Owners run in ascending `order`, until one answers true. Main thread.
using HealthOwner = bool (*)(RE::Actor& actor);
bool AddHealthOwner(std::int32_t order, HealthOwner owner);
}
