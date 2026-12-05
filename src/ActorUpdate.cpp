#include "fusionframework/Game.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/Hooks.h"

#include "ActorUpdateInternal.h"
#include "Ordered.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <vector>

namespace fusionframework::actors {
namespace {
// Actor::RestoreHealth and Actor::UpdateMagic, {OG 1.10.163, NG, AE}.
constexpr REL::ID kRestoreHealth{ 90360, 2230971, 2230971 };
constexpr REL::ID kUpdateMagic{ 1275301, 2231313, 2231313 };
constexpr REL::ID kGetBaseActorValue{ 816656, 2230982, 2230982 };
// Actor::Stagger: AE by its callers (DoHitMe, StaggerEffect::Start) and its SetStaggerMagnitude callee. It returns
// whether the stagger ran (decompiled OG: char).
constexpr REL::ID kStagger{ 1140790, 2230135, 2230135 };
constexpr REL::ID kUseAmmo{ 228455, 2231061, 2231061 };

using UpdateFn = void (*)(RE::Actor*, float);
UpdateFn originalRestore{};
UpdateFn originalUpdateMagic{};
using BaseValueFn = float (*)(const RE::ActorValueOwner*, const RE::ActorValueInfo&);
BaseValueFn originalBaseValue{};
detail::Ordered<BaseValueOverride> baseValueOverrides;
internal::StaggerFn originalStagger{};
detail::Ordered<StaggerFilter> staggerFilters;
std::atomic<internal::StaggerAround> staggerAround{};
using UseAmmoFn = std::uint32_t (*)(RE::Actor*, const RE::BGSObjectInstance*, std::uint32_t, std::uint32_t);
UseAmmoFn originalUseAmmo{};
detail::Ordered<BeforeUseAmmo> beforeAmmo;
detail::Ordered<AfterUseAmmo> afterAmmo;
// Filled at load (plugin load and kGameDataReady, before any actor updates); read-only after.
std::vector<Callback> perFrame;
std::vector<Callback> everyRestore;
std::vector<Callback> afterMagic;
thread_local RE::Actor* updatingMagic{};
// UpdateMagic runs on parallel actor-update jobs and consumers keep unlocked per-actor globals. Recursive: a callback
// can make the engine restore the same actor again on this thread.
std::recursive_mutex perFrameLock;

void Add(std::vector<Callback>& list, Callback callback)
{
    if (callback && std::ranges::find(list, callback) == list.end()) list.push_back(callback);
}

// RestoreHealth runs from several callers; only the one inside UpdateMagic is the per-frame tick.
void RestoreHealth(RE::Actor* actor, float seconds)
{
    originalRestore(actor, seconds);
    if (!actor) return;
    for (const auto callback : everyRestore) callback(actor, seconds);
    if (actor == updatingMagic && std::isfinite(seconds) && seconds > 0.0F) {
        const std::scoped_lock lock(perFrameLock);
        for (const auto callback : perFrame) callback(actor, seconds);
    }
}

void UpdateMagic(RE::Actor* actor, float seconds)
{
    const auto previous = updatingMagic;
    updatingMagic = actor;
    originalUpdateMagic(actor, seconds);
    updatingMagic = previous;
    if (actor)
        for (const auto callback : afterMagic) callback(actor, seconds);
}

float BaseValue(const RE::ActorValueOwner* owner, const RE::ActorValueInfo& value)
{
    auto* actor = const_cast<RE::Actor*>(static_cast<const RE::Actor*>(owner));
    float result{};
    bool answered{};
    baseValueOverrides.ForEach([&](BaseValueOverride override) { answered = answered || override(*actor, value, result); });
    return answered ? result : originalBaseValue(owner, value);
}

bool Stagger(RE::Actor* actor, std::int32_t magnitude, RE::BGSAction* action, const RE::HitData* hit)
{
    bool allowed = true;
    if (actor) staggerFilters.ForEach([&](StaggerFilter filter) { allowed = allowed && filter(*actor, magnitude, action, hit); });
    if (!allowed) return false;
    const auto around = staggerAround.load(std::memory_order_acquire);
    return around ? around(originalStagger, actor, magnitude, action, hit) : originalStagger(actor, magnitude, action, hit);
}

std::uint32_t UseAmmo(RE::Actor* actor, const RE::BGSObjectInstance* item, std::uint32_t index, std::uint32_t shots)
{
    if (!actor) return originalUseAmmo(actor, item, index, shots);
    beforeAmmo.ForEach([&](BeforeUseAmmo listener) { listener(*actor, item, index, shots); });
    const auto remaining = originalUseAmmo(actor, item, index, shots);
    afterAmmo.ForEach([&](AfterUseAmmo listener) { listener(*actor, item, index, shots, remaining); });
    return remaining;
}
}

void OnUpdate(Callback callback) { Add(perFrame, callback); }

void OnRestoreHealth(Callback callback) { Add(everyRestore, callback); }

void OnUpdateMagic(Callback callback) { Add(afterMagic, callback); }

void AddBaseValueOverride(std::int32_t order, BaseValueOverride override)
{
    if (override) baseValueOverrides.Add(order, override);
}

float NativeBaseValue(RE::Actor& actor, const RE::ActorValueInfo& value)
{
    static const REL::Relocation<BaseValueFn> engine{ kGetBaseActorValue };
    const auto native = originalBaseValue ? originalBaseValue : engine.get();
    return native(static_cast<const RE::ActorValueOwner*>(&actor), value);
}

void AddStaggerFilter(std::int32_t order, StaggerFilter filter)
{
    if (filter) staggerFilters.Add(order, filter);
}

void BeforeAmmo(std::int32_t order, BeforeUseAmmo listener)
{
    if (listener) beforeAmmo.Add(order, listener);
}

void AfterAmmo(std::int32_t order, AfterUseAmmo listener)
{
    if (listener) afterAmmo.Add(order, listener);
}

namespace internal {
void SetStaggerAround(StaggerAround around) { staggerAround.store(around, std::memory_order_release); }
}

// Each hook goes in the first time a callback needs it, so FusionFramework's modules can install one after another.
bool Install()
{
    std::vector<hooks::Hook> list;
    if (!originalRestore && (!perFrame.empty() || !everyRestore.empty()))
        list.push_back({ kRestoreHealth, reinterpret_cast<void*>(&RestoreHealth), reinterpret_cast<void**>(&originalRestore) });
    if (!originalUpdateMagic && (!perFrame.empty() || !afterMagic.empty()))
        list.push_back({ kUpdateMagic, reinterpret_cast<void*>(&UpdateMagic), reinterpret_cast<void**>(&originalUpdateMagic) });
    if (!originalBaseValue && !baseValueOverrides.Empty())
        list.push_back({ kGetBaseActorValue, reinterpret_cast<void*>(&BaseValue), reinterpret_cast<void**>(&originalBaseValue) });
    if (!originalStagger && (!staggerFilters.Empty() || staggerAround.load()))
        list.push_back({ kStagger, reinterpret_cast<void*>(&Stagger), reinterpret_cast<void**>(&originalStagger) });
    if (!originalUseAmmo && (!beforeAmmo.Empty() || !afterAmmo.Empty()))
        list.push_back({ kUseAmmo, reinterpret_cast<void*>(&UseAmmo), reinterpret_cast<void**>(&originalUseAmmo) });
    return list.empty() || hooks::Install(list, "actor update");
}
}
