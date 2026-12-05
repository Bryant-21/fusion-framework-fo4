#pragma once
#include <cstdint>

namespace RE {
class Actor;
class BGSAction;
class HitData;
}

namespace fusionframework::actors::internal {
using StaggerFn = bool (*)(RE::Actor*, std::int32_t, RE::BGSAction*, const RE::HitData*);
// FusionFramework's own scope around the engine's Actor::Stagger, after every filter allowed it: bow stagger's
// fractional magnitude. One only; call actors::Install() after setting it.
using StaggerAround = bool (*)(StaggerFn original, RE::Actor*, std::int32_t, RE::BGSAction*, const RE::HitData*);
void SetStaggerAround(StaggerAround around);
}
