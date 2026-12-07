#include "fusionframework/Game.h"

#include "DialogueConditionScope.h"
#include "StoryScopeRules.h"

#include "fusionframework/Hooks.h"

namespace fusionfixes::dialoguescope {
namespace {
using Evaluate = bool (*)(const RE::TESCondition*, RE::TESObjectREFR*, RE::TESObjectREFR*);
using EvaluateScoped = bool (*)(const RE::TESCondition*, RE::ConditionCheckParams&);
Evaluate original{};
EvaluateScoped scoped{};
storyscope::Owners<const RE::TESConditionItem*, const RE::TESQuest*> owners;

// TESTopicInfo::CheckCondition evaluates a dialogue line with its topic's quest as scope. XDI evaluates lines itself
// through this unscoped overload, so alias conditions (GetIsAliasRef, run on an alias) see no quest and fail. XDI passes
// a stack copy of the condition list, so the index is by head, not by TESCondition address.
bool EvaluateWithQuest(const RE::TESCondition* conditions, RE::TESObjectREFR* subject, RE::TESObjectREFR* target)
{
    const auto* quest = conditions ? owners.MissingScope(conditions->head, nullptr) : nullptr;
    if (!quest) return original(conditions, subject, target);
    RE::ConditionCheckParams params{};
    params.actionRef = subject;
    params.targetRef = target;
    params.scopeQuest = quest;
    return scoped(conditions, params);
}
}

bool Install()
{
    // No game caller of the unscoped overload passes a dialogue line's conditions, so without XDI the hook never helps.
    if (!::GetModuleHandleW(L"XDI.dll")) {
        spdlog::info("dialogue condition scope: XDI.dll not loaded; not needed");
        return true;
    }
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return false;
    for (const auto* topic : data->GetFormArray<RE::TESTopic>()) {
        if (!topic || !topic->ownerQuest) continue;
        for (std::uint32_t i = 0; topic->topicInfos && i < topic->numTopicInfos; ++i) {
            if (const auto* info = topic->topicInfos[i]) owners.Add(info->objConditions.head, topic->ownerQuest);
        }
    }
    if (owners.empty()) return true;

    scoped = REL::Relocation<EvaluateScoped>{ RE::ID::TESCondition::IsTrue_Params }.get();
    const fusionframework::hooks::Hook hook{ RE::ID::TESCondition::IsTrue, reinterpret_cast<void*>(&EvaluateWithQuest),
        reinterpret_cast<void**>(&original) };
    if (!fusionframework::hooks::Install(hook, "dialogue condition scope")) return false;
    spdlog::info("dialogue condition scope: owning quest supplied for {} dialogue condition lists", owners.size());
    return true;
}
}
