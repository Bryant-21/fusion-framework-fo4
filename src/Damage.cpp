#include "fusionframework/Game.h"
#include "fusionframework/Damage.h"
#include "fusionframework/Hooks.h"

#include "GameIDs.h"
#include "Ordered.h"
#include "fixes/PatchRuntime.h"
#include <REL/Trampoline.h>

#include <atomic>
#include <cmath>
#include <span>

namespace fusionframework::damage {
namespace {
using HealthFn = void (*)(RE::Actor*, RE::HitData*);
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
HealthFn originalHealth{};
REL::Trampoline healthTrampoline{ "FusionFramework_HealthDamage" };
detail::Ordered<HealthModifier> healthModifiers;
std::atomic<bool> tracePlayerHealth{false};

void HealthHook(RE::Actor* target, RE::HitData* hit)
{
    using enum RE::HitData::Flag;
    if (target && hit && std::isfinite(hit->healthDamage) && hit->healthDamage > 0.0F &&
        hit->flags.none(kPredictDamage, kPredictBaseDamage)) {
        const auto aggressor = hit->aggressor.get();
        std::uint32_t limb;
        // The limb, as IIF reads it; CommonLib names this slot differently.
        std::memcpy(&limb, reinterpret_cast<const std::byte*>(hit) + 0xD0, sizeof(limb));
        HealthHit context{
            *target, aggressor.get(),
            hit->weapon.object ? hit->weapon.object->As<RE::TESObjectWEAP>() : nullptr,
            hit->weapon.instanceData.get(), hit->ammo, static_cast<std::uint32_t>(hit->flags.get()),
            limb, hit->healthDamage
        };
        healthModifiers.ForEach([&](HealthModifier modifier) {
            const auto result = modifier(context);
            if (std::isfinite(result) && result >= 0.0F) context.amount = result;
        });
        const float input = hit->healthDamage;
        hit->healthDamage = context.amount;
        if (context.amount != input && tracePlayerHealth.load(std::memory_order_relaxed) && target->IsPlayerRef()) {
            static std::atomic<unsigned> samples{0};
            const auto sample = samples.fetch_add(1, std::memory_order_relaxed) + 1;
            if (sample <= 64) {
                const auto* values = RE::ActorValue::GetSingleton();
                if (values && values->health) {
                    const float before = target->GetActorValue(*values->health);
                    originalHealth(target, hit);
                    const float after = target->GetActorValue(*values->health);
                    spdlog::info("health damage: sample={} limb={} input={} submitted={} hp_before={} hp_after={} hp_loss={}",
                        sample, context.limb, input, context.amount, before, after, before - after);
                    return;
                }
            }
        }
    }
    originalHealth(target, hit);
}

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

void EnablePlayerHealthTrace() noexcept
{
    tracePlayerHealth.store(true, std::memory_order_relaxed);
}

bool AddHealthModifier(std::int32_t order, HealthModifier modifier)
{
    if (!modifier) return false;
    const std::scoped_lock lock(installMutex);
    if (!originalHealth) {
        constexpr auto feature = "health damage";
        constexpr std::array<std::uint8_t, 14> expectedOg{
            0xE8, 0xCA, 0x08, 0x0A, 0x00, 0x48, 0x85, 0xFF, 0x74, 0x36, 0x48, 0x8B, 0xCF, 0xE8
        };
        constexpr std::array<std::uint8_t, 14> expectedNgAe{
            0xE8, 0x84, 0x50, 0x08, 0x00, 0x48, 0x85, 0xFF, 0x0F, 0x84, 0xD8, 0xFC, 0xFF, 0xFF
        };
        constexpr std::array<std::uint8_t, 14> expectedNg{
            0xE8, 0xB4, 0x50, 0x08, 0x00, 0x48, 0x85, 0xFF, 0x0F, 0x84, 0xD8, 0xFC, 0xFF, 0xFF
        };

        const auto version = REX::FModule::GetExecutingModule().GetFileVersion();
        std::uintptr_t siteOffset = 0;
        std::uintptr_t originalOffset = 0;
        std::span<const std::uint8_t> expected;
        if (version == REL::Version(1, 10, 163, 0)) {
            siteOffset = 0xD60D61;
            originalOffset = 0xE01630;
            expected = expectedOg;
        } else if (version == REL::Version(1, 10, 984, 0)) {
            siteOffset = 0xBC7C17;
            originalOffset = 0xC4CCD0;
            expected = expectedNg;
        } else if (version == REL::Version(1, 11, 221, 0)) {
            siteOffset = 0xC4D887;
            originalOffset = 0xCD2910;
            expected = expectedNgAe;
        } else if (version == REL::Version(1, 11, 240, 0)) {
            siteOffset = 0xC4DC17;
            originalOffset = 0xCD2CA0;
            expected = expectedNgAe;
        } else {
            spdlog::warn("{} unchanged: unsupported runtime {}", feature, version.string());
            return false;
        }

        const auto base = reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(nullptr));
        const auto site = base + siteOffset;
        if (!base || !fusionfixes::VerifySite(feature, site, expected)) return false;
        healthTrampoline.create(16);
        originalHealth = reinterpret_cast<HealthFn>(base + originalOffset);
        healthTrampoline.write_call<5>(site, &HealthHook);
        spdlog::info("{}: task call installed for {}", feature, version.string());
    }
    healthModifiers.Add(order, modifier);
    return true;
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
