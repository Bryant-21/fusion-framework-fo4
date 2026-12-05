#pragma once
// Actor hooks shared by every B21 mod. FusionFramework.dll owns each detour once, installed by the first Install()
// that has a callback needing it; before 1.2.0 every consumer compiled its own copy and detoured the same functions.
#include <cstdint>

namespace RE {
class Actor;
class ActorValueInfo;
class BGSAction;
class BGSObjectInstance;
class HitData;
}

namespace fusionframework::actors {
using Callback = void (*)(RE::Actor* actor, float seconds);

// Per actor, per frame (game time: paused with the game): Actor::RestoreHealth when Actor::UpdateMagic calls it,
// after the native restore. Calls with no elapsed time are skipped. UpdateMagic runs on parallel actor-update job
// threads, not the main thread; these callbacks are serialized, one at a time across all threads.
void OnUpdate(Callback callback);
// Every Actor::RestoreHealth call, whoever makes it, after the native restore.
void OnRestoreHealth(Callback callback);
// Every Actor::UpdateMagic call, after the native update, unserialized on the actor-update job threads; `seconds` is
// UpdateMagic's own argument (0 on the per-frame path).
void OnUpdateMagic(Callback callback);

// Actor::GetBaseActorValue. Overrides run in ascending `order` (registration order within one); the first that
// returns true has answered with `result`, and the engine and the later overrides are not asked. Any thread.
using BaseValueOverride = bool (*)(RE::Actor& actor, const RE::ActorValueInfo& value, float& result);
void AddBaseValueOverride(std::int32_t order, BaseValueOverride override);
// The engine's own base value, past every override: for an override that reads other values.
float NativeBaseValue(RE::Actor& actor, const RE::ActorValueInfo& value);

// Actor::Stagger (a hit, knock or StaggerEffect running its stagger action). Filters run in ascending `order`; the
// first that returns false keeps the stagger from running (the engine call reports false). Main or job threads.
using StaggerFilter = bool (*)(RE::Actor& actor, std::int32_t magnitude, RE::BGSAction* action, const RE::HitData* hit);
void AddStaggerFilter(std::int32_t order, StaggerFilter filter);

// Actor::UseAmmo (a shot taking ammunition from the magazine and inventory). Before listeners run in ascending
// `order` and may change the shot count; after listeners see the count used and the engine's remaining ammunition.
// `item` may be null.
using BeforeUseAmmo = void (*)(RE::Actor& actor, const RE::BGSObjectInstance* item, std::uint32_t equipIndex, std::uint32_t& shots);
using AfterUseAmmo = void (*)(RE::Actor& actor, const RE::BGSObjectInstance* item, std::uint32_t equipIndex, std::uint32_t shots,
    std::uint32_t remaining);
void BeforeAmmo(std::int32_t order, BeforeUseAmmo listener);
void AfterAmmo(std::int32_t order, AfterUseAmmo listener);

// Load time only: register, then install. Installs only the hooks a registered callback still lacks;
// false when the hooks failed (logged).
bool Install();
}
