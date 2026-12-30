#pragma once
// Firing points for actors the engine has none for. Combat aim then starts at the actor's feet, where the ground is in
// the way. One Actor::GetFireLocationOffset detour serves every provider; it is installed with the first.
#include <cstdint>

namespace RE {
class Actor;
class NiPoint3;
}

namespace fusionframework::firelocation {
// The offset in actor space for the item at `equipIndex`, or false without one. Ascending `order`, the first answer wins.
// Called on combat threads.
using Provider = bool (*)(RE::Actor& actor, std::uint32_t equipIndex, RE::NiPoint3& offset);
bool Provide(std::int32_t order, Provider provider);
}
