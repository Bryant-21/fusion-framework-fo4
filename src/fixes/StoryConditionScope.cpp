#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "StoryConditionScope.h"
#include "StoryScopeRules.h"

#include "fusionframework/Hooks.h"

namespace fusionfixes::storyscope {
namespace {
using EvaluateScoped = bool (*)(const RE::TESCondition*, RE::ConditionCheckParams&);
EvaluateScoped scoped{};
std::unordered_map<const RE::TESConditionItem*, const RE::TESQuest*> owners;

// Story Manager evaluates a candidate quest's start conditions with no scopeQuest, so a Use Aliases
// condition skips alias resolution and the engine reads the alias index as a reference pointer.
bool EvaluateWithQuest(const RE::TESCondition* conditions, RE::ConditionCheckParams& params)
{
    const auto* quest = conditions ? MissingScope(owners, conditions->head, params.scopeQuest) : nullptr;
    if (!quest) return scoped(conditions, params);

    auto ownedParams = params;
    ownedParams.scopeQuest = quest;
    const bool result = scoped(conditions, ownedParams);
    params.outDispFailure = ownedParams.outDispFailure;
    return result;
}
}

bool Install()
{
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return false;
    for (const auto* quest : data->GetFormArray<RE::TESQuest>()) {
        if (quest) AddOwner(owners, quest->storyManagerConditions.head, quest);
    }
    if (owners.empty()) return true;

    scoped = REL::Relocation<EvaluateScoped>{ fusionframework::ids::Conditions::IsTrueScoped }.get();
    const fusionframework::hooks::Hook hook{ reinterpret_cast<std::uintptr_t>(scoped),
        reinterpret_cast<void*>(&EvaluateWithQuest), reinterpret_cast<void**>(&scoped) };
    if (!fusionframework::hooks::Install(hook, "story condition scope")) return false;
    spdlog::info("story condition scope: owning quest supplied for {} start-condition lists", owners.size());
    return true;
}
}
