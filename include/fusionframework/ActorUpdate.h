#pragma once
// Actor hooks shared by every B21 mod. FusionFramework.dll owns each detour once, installed by the first Install()
// that has a callback needing it.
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

// Per actor, per frame (game time, so it pauses with the game). Runs after the native restore, when Actor::UpdateMagic
// calls Actor::RestoreHealth. Calls with no elapsed time are skipped. UpdateMagic runs on parallel actor-update job
// threads, not the main thread. These callbacks are serialized, so only one runs at a time across all threads.
void OnUpdate(Callback callback);
// Every Actor::RestoreHealth call, whoever makes it, after the native restore.
void OnRestoreHealth(Callback callback);
// Every Actor::UpdateMagic call, after the native update. Not serialized: it runs on the actor-update job threads.
// `seconds` is UpdateMagic's own argument (0 on the per-frame path).
void OnUpdateMagic(Callback callback);

// Actor::GetBaseActorValue. Overrides run in ascending `order` (registration order within one). The first that
// returns true has answered with `result`, and neither the engine nor the later overrides are asked. Any thread.
using BaseValueOverride = bool (*)(RE::Actor& actor, const RE::ActorValueInfo& value, float& result);
void AddBaseValueOverride(std::int32_t order, BaseValueOverride override);
// The engine's own base value, past every override. For an override that reads other values.
float NativeBaseValue(RE::Actor& actor, const RE::ActorValueInfo& value);

// Actor::Stagger (a hit, knock or StaggerEffect running its stagger action). Filters run in ascending `order`. The
// first that returns false stops the stagger from running (the engine call reports false). Main or job threads.
using StaggerFilter = bool (*)(RE::Actor& actor, std::int32_t magnitude, RE::BGSAction* action, const RE::HitData* hit);
void AddStaggerFilter(std::int32_t order, StaggerFilter filter);

// Actor::UseAmmo (a shot taking ammunition from the magazine and inventory). Before listeners run in ascending
// `order` and may change the shot count. After listeners see the count used and the engine's remaining ammunition.
// `item` may be null.
using BeforeUseAmmo = void (*)(RE::Actor& actor, const RE::BGSObjectInstance* item, std::uint32_t equipIndex, std::uint32_t& shots);
using AfterUseAmmo = void (*)(RE::Actor& actor, const RE::BGSObjectInstance* item, std::uint32_t equipIndex, std::uint32_t shots,
    std::uint32_t remaining);
void BeforeAmmo(std::int32_t order, BeforeUseAmmo listener);
void AfterAmmo(std::int32_t order, AfterUseAmmo listener);

// Load time only: register, then install. Installs only the hooks a registered callback still lacks.
// Returns false when the hooks failed (logged).
bool Install();
}
