#include "fusionframework/Game.h"

#include "DialogueConditionScope.h"

#include "SceneTopics.h"
#include "fusionframework/Hooks.h"

#include <Psapi.h>
#include <intrin.h>

namespace fusionfixes::dialoguescope {
namespace {
using Evaluate = bool (*)(const RE::TESCondition*, RE::TESObjectREFR*, RE::TESObjectREFR*);
using EvaluateScoped = bool (*)(const RE::TESCondition*, RE::ConditionCheckParams&);
Evaluate original{};
EvaluateScoped scoped{};
std::uintptr_t xdi{}, xdiSize{};

// A choice in a converted conversation only starts a scene that says another quest's answer. The choice carries that
// answer's conditions, except those about the other quest's aliases, which mean nothing to its own quest: it showed at any
// time, and picking it got no reply. So the answer is asked too.
bool AnswerCanBeSaid(const RE::BGSScene* scene, const RE::TESCondition* choice, RE::TESObjectREFR* player, RE::TESObjectREFR* speaker)
{
    // XDI hands over its own copy of the list, so only its first condition tells which choice this is.
    if (!choice->head) return true;
    for (const auto* action : scene->actions) {
        if (!action || action->GetActionType() != RE::SCENE_ACTION_TYPE::kPlayerDialogue) continue;
        const auto* talk = static_cast<const RE::BGSSceneActionPlayerDialogue*>(action);
        for (std::size_t slot = 0; slot < std::size(talk->responseTopics); ++slot) {
            const auto* choices = talk->responseTopics[slot];
            const auto* replies = talk->pNPCResponseTopics[slot];
            if (!choices || !replies) continue;
            for (std::uint32_t i = 0; i < std::min(choices->numTopicInfos, replies->numTopicInfos); ++i) {
                if (!choices->topicInfos[i] || choices->topicInfos[i]->objConditions.head != choice->head) continue;
                const auto* answer = replies->topicInfos[i] ? replies->topicInfos[i]->GetScene() : nullptr;
                return !answer || scenetopics::HasLineToSay(answer, speaker, player);
            }
        }
    }
    return true;
}

// TESTopicInfo::CheckCondition evaluates a dialogue line with its topic's quest as scope. XDI evaluates lines itself
// through this unscoped overload, so alias conditions (GetIsAliasRef, run on an alias) see no quest and fail. Its lines
// are always those of the player's current scene. They cannot be listed up front: a quest's lines are loaded each time
// it starts.
bool EvaluateWithQuest(const RE::TESCondition* conditions, RE::TESObjectREFR* subject, RE::TESObjectREFR* target)
{
    if (reinterpret_cast<std::uintptr_t>(_ReturnAddress()) - xdi >= xdiSize) return original(conditions, subject, target);
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* scene = player ? player->GetCurrentScene() : nullptr;
    if (!scene || !scene->parentQuest) return original(conditions, subject, target);
    RE::ConditionCheckParams params{};
    params.actionRef = subject;
    params.targetRef = target;
    params.scopeQuest = scene->parentQuest;
    return scoped(conditions, params) && AnswerCanBeSaid(scene, conditions, subject, target);
}
}

bool Install()
{
    const auto module = ::GetModuleHandleW(L"XDI.dll");
    if (!module) {
        spdlog::info("dialogue condition scope: XDI.dll not loaded; not needed");
        return true;
    }
    MODULEINFO info{};
    if (!::GetModuleInformation(::GetCurrentProcess(), module, &info, sizeof(info))) return false;
    xdi = reinterpret_cast<std::uintptr_t>(module);
    xdiSize = info.SizeOfImage;
    scoped = REL::Relocation<EvaluateScoped>{ RE::ID::TESCondition::IsTrue_Params }.get();
    const fusionframework::hooks::Hook hook{ RE::ID::TESCondition::IsTrue, reinterpret_cast<void*>(&EvaluateWithQuest),
        reinterpret_cast<void**>(&original) };
    if (!fusionframework::hooks::Install(hook, "dialogue condition scope")) return false;
    spdlog::info("dialogue condition scope: lines XDI evaluates see the quest of the player's scene");
    return true;
}
}
