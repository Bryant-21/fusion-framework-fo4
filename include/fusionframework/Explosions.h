#pragma once
// Explosions as they spawn, shared by every B21 mod that reacts to them. FusionFramework.dll owns the
// SpawnExplosion detour; it is installed with the first listener. Register at kGameDataReady, main thread.
#include <cstddef>
#include <cstdint>

#include <RE/Fallout.h>

namespace fusionframework::explosions {
// The engine's argument block for SpawnExplosion.
struct alignas(16) SpawnData {
    RE::BGSExplosion* base;
    RE::TESObjectCELL* cell;
    RE::TESObjectREFR* owner;
    RE::TESObjectREFR* explodedRef;
    RE::TESObjectREFR* source;  // the projectile, when one exploded
    RE::MagicItem* spell;
    RE::EffectItem* effect;
    RE::MagicCaster* caster;
    RE::NiPoint3 origin;
    RE::NiMatrix3 rotation;
    float scale;
};
static_assert(offsetof(SpawnData, source) == 0x20);
static_assert(sizeof(SpawnData) == 0x90);

// After the engine spawned it; `explosion` may be null.
using Listener = void (*)(RE::Explosion* explosion, const SpawnData& data);
// Listeners run in ascending `order`.
bool AddListener(std::int32_t order, Listener listener);

// Explosion::CheckInit3D, which loads an explosion's 3D, starts its sounds and shakes the camera. The detour is
// installed with the first listener. Ascending `order` on both sides.
using InitBefore = void (*)(RE::Explosion* explosion);
bool BeforeInit3D(std::int32_t order, InitBefore listener);
// `initialized`: what the engine returned (the 3D is in).
using InitAfter = void (*)(RE::Explosion* explosion, bool initialized);
bool AfterInit3D(std::int32_t order, InitAfter listener);
}
