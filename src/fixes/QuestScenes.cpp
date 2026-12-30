#include "fusionframework/Game.h"

#include "QuestScenes.h"

#include <chrono>
#include <vector>

// A plugin without the header's list of scenes and topics (TNAM) loses every scene and topic property of a quest that has not
// started: the game cannot tell the type of a form it has not made yet. The save keeps the None, and after a load the game only
// fills constant properties again, so a repaired plugin alone does not help that save.
namespace fusionfixes::questscenes {
namespace {
using ScriptPtr = RE::BSTSmartPointer<RE::BSScript::BoundScript>;
using ObjectPtr = RE::BSTSmartPointer<RE::BSScript::Object>;

struct Attached {
    std::size_t handle;
    std::vector<ScriptPtr> scripts;
};

bool OnQuest(const RE::BSScript::IObjectHandlePolicy& handles, std::size_t handle)
{
    std::uint32_t type{};
    return handles.GetHandleType(handle, type) &&
        (type == RE::BSScript::GetVMTypeID<RE::TESQuest>() || type == RE::BSScript::GetVMTypeID<RE::BGSRefAlias>() ||
            type == RE::BSScript::GetVMTypeID<RE::BGSLocAlias>() || type == RE::BSScript::GetVMTypeID<RE::BGSRefCollectionAlias>());
}

std::vector<Attached> QuestScripts(RE::BSScript::ObjectBindPolicy& binder, const RE::BSScript::IObjectHandlePolicy& handles)
{
    std::vector<Attached> found;
    const std::scoped_lock lock{ binder.attachedScriptsLock };
    for (auto& [handle, scripts] : binder.attachedScripts) {
        if (!OnQuest(handles, handle)) continue;
        auto& entry = found.emplace_back(handle);
        for (const auto& script : scripts)
            if (script) entry.scripts.push_back(script);
    }
    return found;
}
}

void AfterLoad()
{
    auto* game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm) return;
    const auto start = std::chrono::steady_clock::now();
    auto& binder = vm->GetObjectBindPolicy();
    const auto& handles = vm->GetObjectHandlePolicy();
    const auto quests = QuestScripts(binder, handles);
    std::uint32_t filled{};
    for (const auto& [handle, scripts] : quests) {
        for (const auto& script : scripts) {
            ObjectPtr object;
            if (!vm->FindBoundObject(handle, script->scriptName.c_str(), false, object, true) || !object || !object->IsInitialized()) continue;
            RE::BSTScrapHashMap<RE::BSFixedString, RE::BSScript::Variable> values;
            std::uint32_t unresolved{};
            binder.ConvertProperties(handle, script, false, values, unresolved);
            for (const auto& [name, value] : values) {
                const auto wanted = value.is<RE::BSScript::Object>() ? RE::BSScript::get<RE::BSScript::Object>(value) : nullptr;
                auto* property = wanted ? object->GetProperty(name) : nullptr;
                if (!property || !property->is<RE::BSScript::Object>() || RE::BSScript::get<RE::BSScript::Object>(*property)) continue;
                const auto form = wanted->GetHandle();
                if (!handles.HandleIsType(RE::BSScript::GetVMTypeID<RE::BGSScene>(), form) &&
                    !handles.HandleIsType(RE::BSScript::GetVMTypeID<RE::TESTopic>(), form))
                    continue;
                *property = value;
                ++filled;
                spdlog::debug("quest scenes: {:016X} {} {} is {:08X} again", handle, script->scriptName.c_str(), name.c_str(), form & 0xFFFFFFFF);
            }
        }
    }
    const auto time = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    spdlog::info("quest scenes: {} empty scene and topic properties filled again, {} quests and aliases with scripts read in {:.1f} ms", filled,
        quests.size(), time);
}
}
