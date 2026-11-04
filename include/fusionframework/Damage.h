#pragma once
// Hit damage and worn resistances, shared by every B21 mod that scales them (Tales' NPC stats, B21_ItemLevels).
// FusionFramework.dll owns the detours of HitData::DetermineCriticalDamage, HitData::CollectDamage's per-type lambda
// and ActorUtils::CalculateDamageTypeResistances; each is installed with its first registration, and with none the
// engine runs untouched. Register at kGameDataReady, main thread.
#include <cstdint>

namespace RE {
class Actor;
class BGSDamageType;
class HitData;
}

namespace fusionframework::damage {
// Physical damage, before the engine computes the crit from it (so the crit scales too). Called only for a hit
// with healthDamage > 0 that is neither an explosion nor a damage prediction. Any thread. Returns a factor; the
// factors of all modifiers multiply.
using HitModifier = float (*)(const RE::HitData& hit);
bool AddHitModifier(std::int32_t order, HitModifier modifier);

// One damage type of a hit: `value` is the type's stored amount (always 1..INT32_MAX; wrapped negatives never
// reach a modifier), `aggressor` the attacker (may be null). Not called for damage predictions. Any thread.
// Returns a factor; the factors of all modifiers multiply.
using TypedModifier = float (*)(const RE::HitData& hit, const RE::BGSDamageType& type, std::uint32_t value,
                                RE::Actor* aggressor);
bool AddTypedModifier(std::int32_t order, TypedModifier modifier);

// After the engine rebuilt `actor`'s typed resistances (equip, unequip, drop, FinishLoadGame): listeners add
// their changes with ModBaseActorValue.
using ResistanceListener = void (*)(RE::Actor& actor);
bool AddResistanceListener(std::int32_t order, ResistanceListener listener);

// Modifiers and listeners run in ascending `order`.
}
