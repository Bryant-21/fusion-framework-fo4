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
class TESAmmo;
class TESObjectWEAP;
class TBO_InstanceData;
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

// What the hit task passes to Actor::DoHitMe, before the engine works out the Health change.
struct HealthHit {
    RE::Actor& target;
    RE::Actor* aggressor;
    const RE::TESObjectWEAP* weapon;
    const RE::TBO_InstanceData* weaponInstance;
    const RE::TESAmmo* ammo;
    std::uint32_t flags;
    std::uint32_t limb;  // RE::HitData::damageLimb.
    float amount;
    // Since 2.1.0: check FusionFramework_Release (Require.h) before reading it. Borrowed for the call; its healthDamage
    // is still the engine's input, `amount` is the running value.
    const RE::HitData* source;
};

// Returns the replacement amount. Negative and non-finite results are ignored.
// Calls can overlap. References are borrowed for the call, and callbacks must
// not register providers or reenter damage processing. Register at kGameDataReady.
// Returns false on unsupported runtimes or if the call site is already patched.
using HealthModifier = float (*)(const HealthHit& hit) noexcept;
bool AddHealthModifier(std::int32_t order, HealthModifier modifier);

// Diagnostic: logs some of the player hits the Health hook changed.
void EnablePlayerHealthTrace() noexcept;

// Modifiers and listeners run in ascending `order`.
}
