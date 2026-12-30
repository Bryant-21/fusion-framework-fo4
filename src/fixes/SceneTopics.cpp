#include "fusionframework/Game.h"

#include "SceneTopics.h"

#include <mutex>
#include <set>
#include <unordered_map>

namespace fusionfixes::scenetopics {
namespace {
using Action = RE::BGSSceneActionDialogue;
using SceneCall = void (*)(Action*, RE::BGSScene*);
constexpr std::size_t kInitItem = 0x02;
constexpr std::size_t kStartAction = 0x12;
constexpr std::size_t kEndAction = 0x13;
constexpr std::size_t kUpdateAction = 0x15;
SceneCall originals[kUpdateAction + 1]{};
std::mutex lock;
std::unordered_map<const Action*, std::uint32_t> otherQuestsTopics;

// The dialogue menu of a converted game is a quest that runs from the start; its scenes say the topics of every other
// quest. The game links a scene to its topic once, when the scene's own quest loads, and that has two faults here:
// - it loads a quest's topics when that quest starts and frees them when it stops, so a later quest's answers were
//   silent and the stages their lines set were never reached;
// - it hands the topic to the scene's quest, so the lines' alias conditions and scripts looked at the wrong quest.
void InitItem(Action* action, RE::BGSScene* scene)
{
    // Until the original has run, the pointer holds the form id from the file.
    auto id = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(action->topic));
    if (id) RE::TESForm::AddCompileIndex(id, scene->GetFile());
    auto* topic = id ? RE::TESForm::GetFormByID<RE::TESTopic>(id) : nullptr;
    auto* quest = topic ? topic->ownerQuest : nullptr;
    originals[kInitItem](action, scene);
    if (quest) topic->ownerQuest = quest;
    const std::scoped_lock guard{ lock };
    if (id && quest != scene->parentQuest) otherQuestsTopics[action] = id;
    else otherQuestsTopics.erase(action);
}

// Looked up on every call that reads it: the topic may have been loaded, or freed, since the last one.
std::uint32_t OtherQuestsTopic(const Action* action)
{
    const std::scoped_lock guard{ lock };
    const auto found = otherQuestsTopics.find(action);
    return found != otherQuestsTopics.end() ? found->second : 0;
}

template <std::size_t Slot>
void WithTopic(Action* action, RE::BGSScene* scene)
{
    if (const auto id = OtherQuestsTopic(action)) action->topic = RE::TESForm::GetFormByID<RE::TESTopic>(id);
    originals[Slot](action, scene);
}

// A script's idle marks an actor, and a marked actor does not turn to its target. The mark outlives the idle until the actor
// ends a line or picks an idle of its own. An action that says nothing but "face the target" exists only to turn the actor, so
// the mark goes once the idle is over (pickNewIdle); while the idle plays, a turn would cut it off.
void StartAction(Action* action, RE::BGSScene* scene)
{
    WithTopic<kStartAction>(action, scene);
    using Flag = Action::Flag;
    if (action->topic || !scene->parentQuest || !action->flags.any(Flag::kFaceTaget) || action->flags.any(Flag::kUseDialogueSubtype)) return;
    const auto ref = scene->parentQuest->GetAliasedRef(action->actorID).get();
    const auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
    auto* high = actor && actor->currentProcess ? actor->currentProcess->high : nullptr;
    if (high && high->pickNewIdle) high->skipVoiceEndIdleStop = false;
}

constexpr std::size_t kDestroyForm = 0x00;
constexpr std::size_t kInitForm = 0x16;
constexpr std::uint32_t kInitialized = 1u << 3;
void* (*destroyLine)(RE::TESTopicInfo*, std::uint32_t){};
void (*initLine)(RE::TESTopicInfo*){};
// Shared line, then the line that says its words.
std::set<std::pair<std::uint32_t, std::uint32_t>> sharers;

template <class Function>
void ForEachSharer(std::uint32_t shared, Function function)
{
    const std::scoped_lock guard{ lock };
    for (auto it = sharers.lower_bound({ shared, 0 }); it != sharers.end() && it->first == shared; ++it)
        if (auto* sharer = RE::TESForm::GetFormByID<RE::TESTopicInfo>(it->second)) function(sharer);
}

// Lines have the first fault too. One that says another's words looks for it once, when it loads itself; when that one's
// quest has not loaded its topics by then, the link is gone for good and the line is silent and runs no script. And when
// the quest stops, the link points at freed memory. So the shared line sets the link when it loads and clears it when it goes.
void InitLine(RE::TESTopicInfo* info)
{
    const bool first = (info->formFlags & kInitialized) == 0;
    auto shared = first ? static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(info->dataInfo)) : 0;
    if (shared) RE::TESForm::AddCompileIndex(shared, info->GetFile());
    initLine(info);
    if (!first) return;
    if (shared) {
        const std::scoped_lock guard{ lock };
        sharers.emplace(shared, info->GetFormID());
    }
    ForEachSharer(info->GetFormID(), [info](RE::TESTopicInfo* sharer) {
        // A quest that starts again loads its lines before any of them looks for its words. A line that has yet to do so
        // still holds the other line's number here, and would read a pointer as one.
        if ((sharer->formFlags & kInitialized) == 0) return;
        if (!sharer->dataInfo) spdlog::debug("scene topics: line {:08X} says the words of {:08X}", sharer->GetFormID(), info->GetFormID());
        sharer->dataInfo = info;
    });
}

void* DestroyLine(RE::TESTopicInfo* info, std::uint32_t flags)
{
    ForEachSharer(info->GetFormID(), [info](RE::TESTopicInfo* sharer) {
        if (sharer->dataInfo == info) sharer->dataInfo = nullptr;
    });
    return destroyLine(info, flags);
}
}

bool HasLineToSay(const RE::BGSScene* scene, RE::TESObjectREFR* speaker, RE::TESObjectREFR* listener)
{
    for (const auto* action : scene->actions) {
        if (!action || action->GetActionType() != RE::SCENE_ACTION_TYPE::kDialogue) continue;
        const auto id = OtherQuestsTopic(static_cast<const Action*>(action));
        const auto* topic = id ? RE::TESForm::GetFormByID<RE::TESTopic>(id) : nullptr;
        if (!topic) continue;
        const std::span lines{ topic->topicInfos, topic->numTopicInfos };
        const bool passes = std::ranges::any_of(lines, [&](const RE::TESTopicInfo* line) {
            RE::ConditionCheckParams params{};
            params.actionRef = speaker;
            params.targetRef = listener;
            params.scopeQuest = topic->ownerQuest;
            return line && line->objConditions.IsTrue(params);
        });
        if (!passes) return false;
    }
    return true;
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::BGSSceneActionDialogue[0] };
    std::copy_n(reinterpret_cast<const SceneCall*>(table.address()), std::size(originals), originals);
    table.write_vfunc(kInitItem, &InitItem);
    table.write_vfunc(kStartAction, &StartAction);
    table.write_vfunc(kEndAction, &WithTopic<kEndAction>);
    table.write_vfunc(kUpdateAction, &WithTopic<kUpdateAction>);
    REL::Relocation<std::uintptr_t> lines{ RE::VTABLE::TESTopicInfo[0] };
    destroyLine = reinterpret_cast<decltype(destroyLine)*>(lines.address())[kDestroyForm];
    initLine = reinterpret_cast<decltype(initLine)*>(lines.address())[kInitForm];
    lines.write_vfunc(kDestroyForm, &DestroyLine);
    lines.write_vfunc(kInitForm, &InitLine);
    spdlog::info("scene topics: a scene or line can say another quest's words, and an actor turns after a script's idle");
}
}
