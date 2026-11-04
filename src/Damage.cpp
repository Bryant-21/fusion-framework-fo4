#include "fusionframework/Game.h"
#include "fusionframework/Damage.h"
#include "fusionframework/Hooks.h"

#include "GameIDs.h"
#include "Ordered.h"

namespace fusionframework::damage {
namespace {
using CriticalFn = float (*)(RE::HitData*);

// Each damage type's value is multiplied by CollectDamage's own damage mult, which lives on its stack.
struct DamageTypeCapture {
    RE::NiPointer<RE::Actor>* target;     // 00
    float* damageMult;                    // 08
    RE::HitData* hit;                     // 10
    RE::NiPointer<RE::Actor>* aggressor;  // 18
};
static_assert(sizeof(DamageTypeCapture) == 0x20);
using DamageTypeFn = std::uint32_t (*)(DamageTypeCapture*, RE::TESForm*, std::uint32_t);
using ResistancesFn = void (*)(RE::Actor*);

detail::Ordered<HitModifier> hitModifiers;
detail::Ordered<TypedModifier> typedModifiers;
detail::Ordered<ResistanceListener> resistanceListeners;
std::mutex installMutex;
CriticalFn originalCritical{};
DamageTypeFn originalDamageType{};
ResistancesFn originalResistances{};

// The callers read healthDamage right after DetermineCriticalDamage, which computes the crit from it.
float CriticalHook(RE::HitData* hit)
{
    using enum RE::HitData::Flag;
    if (hit && hit->healthDamage > 0.0F && hit->flags.none(kExplosion, kPredictDamage, kPredictBaseDamage)) {
        float factor = 1.0F;
        hitModifiers.ForEach([&](HitModifier modifier) { factor *= modifier(*hit); });
        hit->healthDamage *= factor;
    }
    return originalCritical(hit);
}

float TypedFactor(const DamageTypeCapture& capture, RE::TESForm* type, std::uint32_t value)
{
    using enum RE::HitData::Flag;
    const auto* hit = capture.hit;
    const auto* damageType = type ? type->As<RE::BGSDamageType>() : nullptr;
    // A wrapped (negative) u32 scaled up would overflow the engine's float-to-u32 conversion.
    if (!hit || !damageType || hit->flags.any(kPredictDamage, kPredictBaseDamage) || !capture.aggressor ||
        value == 0 || value > 0x7FFFFFFFu)
        return 1.0F;
    auto* aggressor = capture.aggressor->get();
    float factor = 1.0F;
    typedModifiers.ForEach([&](TypedModifier modifier) { factor *= modifier(*hit, *damageType, value, aggressor); });
    return factor;
}

std::uint32_t DamageTypeHook(DamageTypeCapture* capture, RE::TESForm* type, std::uint32_t value)
{
    if (!capture || !capture->damageMult) return originalDamageType(capture, type, value);
    const float factor = TypedFactor(*capture, type, value);
    if (factor == 1.0F) return originalDamageType(capture, type, value);
    // Scale the mult for this type only and put it back.
    const float saved = *capture->damageMult;
    *capture->damageMult = saved * factor;
    const auto result = originalDamageType(capture, type, value);
    *capture->damageMult = saved;
    return result;
}

void ResistancesHook(RE::Actor* actor)
{
    originalResistances(actor);
    if (actor) resistanceListeners.ForEach([&](ResistanceListener listener) { listener(*actor); });
}

template <class Function>
bool InstallOnce(REL::VariantID id, Function replacement, Function& original, const char* name)
{
    const std::scoped_lock lock(installMutex);
    if (original) return true;
    if (!hooks::Install({id, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&original)}, name))
        return false;
    spdlog::info("{}: detour installed", name);
    return true;
}
}

bool AddHitModifier(std::int32_t order, HitModifier modifier)
{
    if (!InstallOnce(ids::Damage::DetermineCriticalDamage, &CriticalHook, originalCritical, "hit damage")) return false;
    hitModifiers.Add(order, modifier);
    return true;
}

bool AddTypedModifier(std::int32_t order, TypedModifier modifier)
{
    if (!InstallOnce(ids::Damage::CollectDamageType, &DamageTypeHook, originalDamageType, "typed damage")) return false;
    typedModifiers.Add(order, modifier);
    return true;
}

bool AddResistanceListener(std::int32_t order, ResistanceListener listener)
{
    if (!InstallOnce(ids::Damage::CalculateDamageTypeResistances, &ResistancesHook, originalResistances,
                     "typed resistances"))
        return false;
    resistanceListeners.Add(order, listener);
    return true;
}
}
