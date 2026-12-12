#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/ResourceAPI.h"
#include "fusionframework/tes/ResourceRules.h"
#include "../GameIDs.h"
#include "BowRuntime.h"
#include "ChildWorldLod.h"
#include "HandCastingRuntime.h"
#include "Progression.h"
#include "Shields.h"
#include "Tes.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/ActorValues.h"
#include "fusionframework/Hooks.h"
#include "fusionhud/Provider.h"

#include <atomic>
#include <memory>
#include <unordered_map>
#include <unordered_set>

namespace fusionframework::tes {
namespace {
using AV = RE::ActorValueInfo;
using ResourceFn = const AV* (*)(const RE::MagicItem*, int);
using PredicateFn = bool (*)(const RE::MagicItem*, int);
using CostFn = float (*)(const RE::MagicItem*, RE::Actor*);
using EffectCostFn = float (*)(const RE::EffectItem*, RE::Actor*);
using AdjustFn = float (*)(const RE::ActorValueOwner*, float, int);
ResourceFn originalResource{};
PredicateFn originalCharge{}, originalSustain{}, originalRelease{};
CostFn originalCost{};
EffectCostFn originalEffectCost{};
AdjustFn originalAdjust{};
std::vector<std::unique_ptr<ResourcePool>> pools;
std::unordered_map<const RE::MagicItem*, const ResourcePool*> spells;
std::unordered_map<const RE::EffectItem*, const ResourcePool*> effects;
std::unordered_set<std::string> owners;
std::atomic<const AV*> hudValue{};
std::atomic<bool> hudDelay{};
thread_local const ResourcePool* costPool{};
bool ready{}, installed{};

struct MagicCasterPrefix {
    std::byte padding[0x28];
    RE::MagicItem* currentSpell;
    std::int32_t state;
};
static_assert(offsetof(MagicCasterPrefix, currentSpell) == 0x28);
static_assert(offsetof(MagicCasterPrefix, state) == 0x30);

const ResourcePool* Find(const RE::MagicItem* spell)
{
    const auto found = spells.find(spell);
    return found == spells.end() ? nullptr : found->second;
}

const AV* GetResource(const RE::MagicItem* spell, int source)
{
    if (const auto* pool = Find(spell)) return pool->value;
    return originalResource(spell, source);
}

bool Uses(rules::CostPhase phase, const RE::MagicItem* spell, int source, PredicateFn original)
{
    return Find(spell) ? rules::UsesResource(phase, static_cast<int>(spell->GetCastingType()), source, spell->GetChargeTime()) : original(spell, source);
}

bool OnCharge(const RE::MagicItem* spell, int source) { return Uses(rules::CostPhase::Charge, spell, source, originalCharge); }
bool OnSustain(const RE::MagicItem* spell, int source) { return Uses(rules::CostPhase::Sustain, spell, source, originalSustain); }
bool OnRelease(const RE::MagicItem* spell, int source) { return Uses(rules::CostPhase::Release, spell, source, originalRelease); }

bool IsCasting(const RE::Actor* actor, const ResourcePool* pool)
{
    for (const auto* caster : actor->magicCasters) {
        if (!caster) continue;
        const auto* state = reinterpret_cast<const MagicCasterPrefix*>(caster);
        if (state->state >= 2 && state->state <= 6 && Find(state->currentSpell) == pool) return true;
    }
    return false;
}

void Restore(RE::Actor* actor, float seconds)
{
    if (actor->IsDead(true)) return;
    const bool player = actor == RE::PlayerCharacter::GetSingleton();
    if (player) hudValue = nullptr;
    for (const auto& pool : pools) {
        const float damaged = actor->GetModifier(RE::ACTOR_VALUE_MODIFIER::kDamage, *pool->value);
        const float maximum = actor->GetPermanentActorValue(*pool->value);
        if (maximum <= 0.0F) continue;
        const float delay = actor->GetBaseActorValue(*pool->delay);
        if (player && !hudValue) {
            hudValue = pool->value;
            hudDelay = delay > 0.0F;
        }
        const auto result = rules::Regenerate(seconds, damaged, maximum, actor->GetActorValue(*pool->rate),
            actor->GetActorValue(*pool->multiplier), pool->combatMultiplier, actor->IsInCombat(), IsCasting(actor, pool.get()), delay, pool->damageDelay);
        if (result.delay != delay) actor->SetBaseActorValue(*pool->delay, result.delay);
        if (result.restored > 0.0F) actor->RestoreActorValue(*pool->value, result.restored);
    }
}

float GetCost(const RE::MagicItem* spell, RE::Actor* actor)
{
    struct Scope {
        const ResourcePool* previous;
        ~Scope() { costPool = previous; }
    } scope{costPool};
    costPool = Find(spell);
    return originalCost(spell, actor);
}

float AdjustCost(const RE::ActorValueOwner* owner, float cost, int skill)
{
    if (costPool && costPool->adjustCost) return costPool->adjustCost(costPool->context, owner, cost, skill);
    return originalAdjust(owner, cost, skill);
}

float GetEffectCost(const RE::EffectItem* effect, RE::Actor* actor)
{
    const auto found = effects.find(effect);
    if (found != effects.end() && effect->effectSetting && found->second->effectCost)
        return found->second->effectCost(found->second->context, effect, actor);
    return originalEffectCost(effect, actor);
}

void ProvideMagicka(void*, FUSIONHUD_Magicka* out)
{
    const auto* value = hudValue.load();
    fusionhud::Claim(out, FUSIONHUD_MAGICKA_ENABLED, &FUSIONHUD_Magicka::enabled, value != nullptr);
    if (!value) return;
    fusionhud::Claim(out, FUSIONHUD_MAGICKA_ACTOR_VALUE, &FUSIONHUD_Magicka::actorValue, value);
    fusionhud::Claim(out, FUSIONHUD_MAGICKA_STATE, &FUSIONHUD_Magicka::state,
        hudDelay.load() ? FUSIONHUD_MAGICKA_REGEN_DELAY : FUSIONHUD_MAGICKA_NORMAL);
}

bool Install()
{
    if (installed) return true;
    static bool subscribed = false;
    if (!subscribed) {
        fusionframework::actors::OnRestoreHealth(&Restore);
        subscribed = true;
    }
    if (!fusionframework::actors::Install()) return false;
    const fusionframework::hooks::Hook hooks[]{
        {ids::Magic::GetAssociatedResource, reinterpret_cast<void*>(&GetResource), reinterpret_cast<void**>(&originalResource)},
        {ids::Magic::UsesResourceWhileCharging, reinterpret_cast<void*>(&OnCharge), reinterpret_cast<void**>(&originalCharge)},
        {ids::Magic::UsesResourceWhileCasting, reinterpret_cast<void*>(&OnSustain), reinterpret_cast<void**>(&originalSustain)},
        {ids::Magic::UsesResourceOnRelease, reinterpret_cast<void*>(&OnRelease), reinterpret_cast<void**>(&originalRelease)},
        {ids::Magic::MagicItemGetCost, reinterpret_cast<void*>(&GetCost), reinterpret_cast<void**>(&originalCost)},
        {ids::Magic::EffectItemGetCost, reinterpret_cast<void*>(&GetEffectCost), reinterpret_cast<void**>(&originalEffectCost)},
        {ids::Magic::AdjustMagicSpellCost, reinterpret_cast<void*>(&AdjustCost), reinterpret_cast<void**>(&originalAdjust)},
    };
    if (!fusionframework::hooks::Install(hooks, "TES resources")) return false;
    if (const auto* host = fusionhud::FindHost()) {
        static FUSIONHUD_Provider provider{};
        provider.size = sizeof(provider);
        provider.name = "FusionFramework";
        provider.magicka = &ProvideMagicka;
        if (!host->registerProvider(&provider)) spdlog::warn("Fusion HUD rejected the magicka provider");
    } else {
        spdlog::info("Fusion HUD absent; magicka regeneration remains active without a bar");
    }
    installed = true;
    return true;
}

bool Register(const char* owner, const ResourcePool* entries, std::uint32_t count, const SpellBinding* bindings, std::uint32_t bindingCount)
{
    if (!ready || !owner || !*owner || owners.contains(owner) || !entries || count == 0 || (bindingCount && !bindings)) return false;
    std::unordered_set<const AV*> values;
    for (const auto& pool : pools) values.insert(pool->value);
    for (std::uint32_t i = 0; i < count; ++i) {
        const auto& pool = entries[i];
        const std::unordered_set<AV*> roles{pool.value, pool.rate, pool.multiplier, pool.delay};
        if (pool.size != sizeof(ResourcePool) || roles.contains(nullptr) || roles.size() != 4 || !values.insert(pool.value).second
            || !std::isfinite(pool.combatMultiplier) || !std::isfinite(pool.damageDelay)) return false;
    }
    auto nextSpells = spells;
    auto nextEffects = effects;
    std::vector<std::unique_ptr<ResourcePool>> added;
    for (std::uint32_t i = 0; i < count; ++i) added.push_back(std::make_unique<ResourcePool>(entries[i]));
    for (std::uint32_t i = 0; i < bindingCount; ++i) {
        const auto& binding = bindings[i];
        if (!binding.spell || binding.pool >= count || !nextSpells.emplace(binding.spell, added[binding.pool].get()).second) return false;
        for (const auto* effect : binding.spell->listOfEffects)
            if (effect) {
                const auto [it, inserted] = nextEffects.emplace(effect, added[binding.pool].get());
                if (!inserted && it->second != added[binding.pool].get()) return false;
            }
    }
    if (!Install()) return false;
    spells.swap(nextSpells);
    effects.swap(nextEffects);
    for (auto& pool : added) {
        auto* resource = pool.get();
        fusionframework::actorvalues::ChainModifiedCallback(*resource->value, [resource](RE::Actor* actor, const AV&, float, float delta, RE::Actor*) {
            if (actor && delta < 0.0F) actor->SetBaseActorValue(*resource->delay, resource->damageDelay);
        });
        pools.push_back(std::move(pool));
    }
    owners.insert(owner);
    spdlog::info("Registered {}: {} resource pools, {} spells; total owners {}", owner, count, bindingCount, owners.size());
    return true;
}
}

void Init()
{
    ready = true;
}

void OnMessage(F4SE::MessagingInterface::Message* message)
{
    if (message->type == F4SE::MessagingInterface::kGameDataReady) {
        shields::Load();
        bows::Load();
        progression::Install();
        childlod::Install();
    }
    if (message->type == F4SE::MessagingInterface::kPreLoadGame) bows::SetLoaded(false);
    if ((message->type == F4SE::MessagingInterface::kPostLoadGame && message->data) || message->type == F4SE::MessagingInterface::kNewGame)
        bows::SetLoaded(true);
    if (message->type == F4SE::MessagingInterface::kPreLoadGame || message->type == F4SE::MessagingInterface::kNewGame) {
        shields::Reset();
        hands::Reset();
        // Registration closes before gameplay: the restore and cost hooks read the pools without a lock.
        ready = false;
        hudValue = nullptr;
        hudDelay = false;
    }
}
}

extern "C" __declspec(dllexport) const fusionframework::tes::ResourceAPI* FusionFramework_GetResourceAPI()
{
    static const fusionframework::tes::ResourceAPI api{sizeof(api), fusionframework::tes::kResourceAbi, &fusionframework::tes::Register};
    return fusionframework::tes::ready ? &api : nullptr;
}
