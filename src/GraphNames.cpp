#include "fusionframework/GraphNames.h"
#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PluginCatalog.h"
#include "GameIDs.h"
#include "GraphNamesInternal.h"
#include "GraphNamesRules.h"

#include <mutex>

namespace fusionframework::graphnames {
namespace {

template <class T>
T& Field(void* object, std::size_t offset)
{
    return *reinterpret_cast<T*>(static_cast<std::byte*>(object) + offset);
}

std::mutex lock;  // everything below, and the tables of the graphs that mods and actors share
std::map<std::string, Names> projects;
std::vector<std::pair<std::string, std::string>> besideEvents;
std::vector<std::string> markers;
std::vector<std::string> slotNames;  // such a variable's slot is the main graph's variable count + its index here

RE::hkContainerHeapAllocator::Allocator& Heap() { return *RE::hkContainerHeapAllocator::GetSingleton(); }

std::span<void*> Behaviors(void* smallArray)
{
    auto& storage = Field<void**>(smallArray, ids::Graph::SmallArrayStorage);
    return { Field<std::int32_t>(smallArray, 0) < 0 ? reinterpret_cast<void**>(&storage) : storage,
             Field<std::uint32_t>(smallArray, ids::Graph::SmallArrayCount) };
}

// BShkbUtils::PerformOncePerLoadBehaviorOperations links the names of a project's graphs, the main one first, before any
// actor uses them: names already in the main graph's tables here are as good as names in its file.
using OncePerLoadFn = void* (*)(void*, const char*, void*, void*, void*);
OncePerLoadFn originalOncePerLoad{};

void AddToMainGraph(void* graphs, const char* rootPath)
{
    const std::scoped_lock guard{ lock };
    const auto project = projects.find(ProjectKey(rootPath ? rootPath : ""));
    if (project == projects.end()) return;
    const auto behaviors = Behaviors(graphs);
    auto* data = behaviors.empty() || !behaviors[0] ? nullptr : Field<void*>(behaviors[0], ids::Graph::BehaviorData);
    auto* strings = data ? Field<void*>(data, ids::Graph::DataStrings) : nullptr;
    auto* values = data ? Field<void*>(data, ids::Graph::DataInitialValues) : nullptr;
    const auto added = strings && values ?
                           Merge({ .eventNames = Field<HkArray<const char*>>(strings, ids::Graph::StringsEventNames),
                                   .eventInfos = Field<HkArray<std::uint32_t>>(data, ids::Graph::DataEventInfos),
                                   .variableNames = Field<HkArray<const char*>>(strings, ids::Graph::StringsVariableNames),
                                   .variableInfos = Field<HkArray<VariableInfo>>(data, ids::Graph::DataVariableInfos),
                                   .words = Field<HkArray<std::uint32_t>>(values, ids::Graph::ValueWords),
                                   .variants = Field<HkArray<void*>>(values, ids::Graph::ValueVariants),
                                   .propertyNames = Field<HkArray<const char*>>(strings, ids::Graph::StringsPropertyNames),
                                   .propertyInfos = Field<HkArray<VariableInfo>>(data, ids::Graph::DataPropertyInfos) },
                               project->second, Heap()) :
                           std::nullopt;
    if (added)
        spdlog::info("graph names: {} events, {} variables and {} properties added to the main graph of '{}'", added->events,
                     added->variables, added->properties, project->first);
    else
        spdlog::error("graph names: the main graph of '{}' cannot take the {} events converted mods need", project->first,
                      project->second.events.size());
}

void* OncePerLoad(void* graphs, const char* rootPath, void* setup, void* eventLinker, void* variableLinker)
{
    AddToMainGraph(graphs, rootPath);
    return originalOncePerLoad(graphs, rootPath, setup, eventLinker, variableLinker);
}

void ListEventsBeside(void* behavior)
{
    auto* data = behavior ? Field<void*>(behavior, ids::Graph::BehaviorData) : nullptr;
    auto* strings = data ? Field<void*>(data, ids::Graph::DataStrings) : nullptr;
    if (!strings) return;
    auto& names = Field<HkArray<const char*>>(strings, ids::Graph::StringsEventNames);
    auto& infos = Field<HkArray<std::uint32_t>>(data, ids::Graph::DataEventInfos);
    const auto lists = [&](std::string_view event) {
        return std::ranges::any_of(std::span(names.data, names.size), [&](const char* name) { return Text(name) && event == Text(name); });
    };
    for (const auto& [beside, event] : besideEvents) {
        if (names.size != infos.size || !lists(beside) || lists(event)) continue;
        if (!Reserve(infos, infos.size + 1, Heap()) || !Reserve(names, names.size + 1, Heap())) return;
        Append(infos, 0u);
        Append(names, static_cast<const char*>(_strdup(event.c_str())));  // the engine keeps the pointer
    }
}

// BSSubBehaviorGraphSingletonData::OnLoadFinished names a subgraph's events from what its behaviours list at this point.
using SubgraphLoadedFn = void (*)(void*);
SubgraphLoadedFn originalSubgraphLoaded{};

void SubgraphLoaded(void* subgraph)
{
    {
        const std::scoped_lock guard{ lock };
        for (auto* behavior : Behaviors(static_cast<std::byte*>(subgraph) + ids::Graph::LoadedBehaviors)) ListEventsBeside(behavior);
    }
    originalSubgraphLoaded(subgraph);
}

// AnimVariableCacheInfo
struct CachedValue {
    RE::BSFixedString name;
    std::uint32_t* word;
};
static_assert(sizeof(CachedValue) == 0x10);

// The actor's graph manager caches the address of each main graph variable. Left on the freed array, a rider's
// bAnimationDriven read as set for good, and the player could not take a step after the ride.
void MoveCachedValues(void* character, void* root, const std::uint32_t* from, std::int32_t count, std::uint32_t* to)
{
    auto* graph = static_cast<std::byte*>(character) - ids::Graph::GraphCharacter;
    auto* holder = Field<void*>(graph, ids::Graph::GraphRootBehavior) == root ? Field<RE::TESObjectREFR*>(graph, ids::Graph::GraphHolder) : nullptr;
    RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
    if (!holder || !holder->GetAnimationGraphManagerImpl(manager) || !manager) {
        spdlog::warn("graph names: no graph manager for the variables that moved");
        return;
    }
    std::int32_t moved{};
    const auto move = [&](std::uint32_t*& word) {
        if (word < from || word >= from + count) return;
        word = to + (word - from);
        ++moved;
    };
    auto& cache = manager->variableCache;
    for (auto& entry : reinterpret_cast<RE::BSTArray<CachedValue>&>(cache.variableCache)) move(entry.word);
    for (auto& slot : cache.variableQuickLookup) move(reinterpret_cast<std::uint32_t*&>(slot));
    spdlog::info("graph names: {} cached variables of {:08X} moved with their array", moved, holder->GetFormID());
}

// hkbBehaviorGraph::activate. The engine holds the actor's graph lock here and the thread has a Havok allocator.
using ActivateFn = void (*)(void*, void*);
ActivateFn originalActivate{};

void Activate(void* behavior, void* context)
{
    originalActivate(behavior, context);
    if (!Field<void*>(context, ids::Graph::ContextBehavior)) return;  // the main graph itself
    auto* root = Field<void*>(context, ids::Graph::ContextRootBehavior);
    if (!root) root = Field<void*>(Field<void*>(context, 0), ids::Graph::CharacterBehavior);
    auto* data = Field<void*>(behavior, ids::Graph::BehaviorData);
    auto* rootData = root ? Field<void*>(root, ids::Graph::BehaviorData) : nullptr;
    auto* values = root ? Field<void*>(root, ids::Graph::BehaviorValues) : nullptr;
    auto* strings = data ? Field<void*>(data, ids::Graph::DataStrings) : nullptr;
    auto* initial = data ? Field<void*>(data, ids::Graph::DataInitialValues) : nullptr;
    auto* rootInitial = rootData ? Field<void*>(rootData, ids::Graph::DataInitialValues) : nullptr;
    if (!values || !strings || !initial || !rootInitial) return;
    const auto& names = Field<HkArray<const char*>>(strings, ids::Graph::StringsVariableNames);
    const auto& infos = Field<HkArray<VariableInfo>>(data, ids::Graph::DataVariableInfos);
    const auto& defaults = Field<HkArray<std::uint32_t>>(initial, ids::Graph::ValueWords);
    auto& toRoot = Field<HkArray<std::int32_t>>(behavior, ids::Graph::BehaviorToRootVariable);
    auto& words = Field<HkArray<std::uint32_t>>(values, ids::Graph::ValueWords);
    const auto rootCount = Field<HkArray<std::uint32_t>>(rootInitial, ids::Graph::ValueWords).size;
    const auto count = names.size;
    if (count <= 0 || count > 4096 || infos.size != count || defaults.size != count || toRoot.size != count || rootCount <= 0 ||
        words.size < rootCount)
        return;
    const std::scoped_lock guard{ lock };
    const auto marked = [&](const char* name) {
        const auto* text = Text(name);
        return text && std::ranges::any_of(markers, [&](const std::string& marker) { return !_strnicmp(text, marker.c_str(), marker.size()); });
    };
    if (std::ranges::none_of(std::span(names.data, count), marked)) return;
    std::vector<std::pair<std::int32_t, std::int32_t>> own;  // the graph's index, the slot
    for (std::int32_t index = 0; index < count; ++index) {
        const auto* name = Text(names.data[index]);
        if (toRoot.data[index] != -1 || infos.data[index].type > kReal || !name) continue;
        const auto found = std::ranges::find(slotNames, std::string_view(name));
        own.emplace_back(index, rootCount + static_cast<std::int32_t>(found - slotNames.begin()));
        if (found == slotNames.end()) slotNames.emplace_back(name);
    }
    if (own.empty()) return;
    const auto size = rootCount + static_cast<std::int32_t>(slotNames.size());
    const auto moved = [&](const std::uint32_t* from, std::uint32_t* to) {
        MoveCachedValues(Field<void*>(context, 0), root, from, words.size, to);
    };
    if (!Reserve(words, size, Heap(), moved)) return;
    while (words.size < size) Append(words, 0u);
    for (const auto& [index, slot] : own) {
        words.data[slot] = defaults.data[index];
        toRoot.data[index] = slot;
    }
    spdlog::info("graph names: {} graph variables given values of their own ({} in the main graph, {} named)", own.size(), rootCount, slotNames.size());
}

template <class Fn>
bool WithSlot(RE::Actor& actor, std::string_view name, Fn&& use)
{
    std::int32_t index{};
    {
        const std::scoped_lock guard{ lock };
        const auto found = std::ranges::find(slotNames, name);
        if (found == slotNames.end()) return false;
        index = static_cast<std::int32_t>(found - slotNames.begin());
    }
    RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
    if (!actor.GetAnimationGraphManagerImpl(manager) || !manager) return false;
    const RE::BSAutoLock updating{ manager->updateLock };
    bool used{};
    for (const auto& graph : manager->graph) {
        auto* root = graph ? Field<void*>(graph.get(), ids::Graph::GraphRootBehavior) : nullptr;
        auto* rootData = root ? Field<void*>(root, ids::Graph::BehaviorData) : nullptr;
        auto* values = root ? Field<void*>(root, ids::Graph::BehaviorValues) : nullptr;
        auto* rootInitial = rootData ? Field<void*>(rootData, ids::Graph::DataInitialValues) : nullptr;
        if (!values || !rootInitial) continue;
        auto& words = Field<HkArray<std::uint32_t>>(values, ids::Graph::ValueWords);
        const auto slot = Field<HkArray<std::uint32_t>>(rootInitial, ids::Graph::ValueWords).size + index;
        if (slot >= words.size) continue;
        use(words.data[slot]);
        used = true;
    }
    return used;
}

// Each hook goes in with the first name that needs it.
void HookMainGraphs()
{
    if (!originalOncePerLoad)
        hooks::Install({ ids::Graph::OncePerLoad, reinterpret_cast<void*>(OncePerLoad), reinterpret_cast<void**>(&originalOncePerLoad) }, "graph names");
}

}

void AddEvents(std::string_view project, const std::vector<std::string>& events)
{
    if (events.empty()) return;
    {
        const std::scoped_lock guard{ lock };
        auto& names = projects[ProjectKey(project)].events;
        names.insert(names.end(), events.begin(), events.end());
    }
    HookMainGraphs();
}

void AddEventBeside(std::string_view beside, std::string_view event)
{
    {
        const std::scoped_lock guard{ lock };
        besideEvents.emplace_back(beside, event);
    }
    if (!originalSubgraphLoaded)
        hooks::Install({ ids::Graph::SubgraphLoaded, reinterpret_cast<void*>(SubgraphLoaded), reinterpret_cast<void**>(&originalSubgraphLoaded) }, "graph names");
}

void AddOwnVariables(std::string_view marker)
{
    {
        const std::scoped_lock guard{ lock };
        markers.emplace_back(marker);
    }
    if (!originalActivate)
        hooks::Install({ ids::Graph::BehaviorActivate, reinterpret_cast<void*>(Activate), reinterpret_cast<void**>(&originalActivate) }, "graph names");
}

bool SetWord(RE::Actor& actor, std::string_view name, std::uint32_t word)
{
    return WithSlot(actor, name, [&](std::uint32_t& slot) { slot = word; });
}

bool GetWord(RE::Actor& actor, std::string_view name, std::uint32_t& word)
{
    return WithSlot(actor, name, [&](std::uint32_t& slot) { word = slot; });
}

namespace internal {
void LoadCatalogs()
{
    auto documents = catalog::LoadDocuments("FusionFramework", "GraphNames");
    // Ours for conversions made before they listed their names. A conversion's own list comes first: the first of a name counts.
    std::ranges::move(catalog::LoadDocuments("FusionFramework", "GraphNames/Defaults"), std::back_inserter(documents));
    for (const auto& document : documents) {
        std::string error;
        auto parsed = Parse(document.json, error);
        if (!parsed) {
            spdlog::error("graph names: {}: {}", document.plugin, error);
            continue;
        }
        const std::scoped_lock guard{ lock };
        for (auto& [project, names] : *parsed) {
            auto& into = projects[project];
            std::ranges::move(names.events, std::back_inserter(into.events));
            std::ranges::move(names.variables, std::back_inserter(into.variables));
            std::ranges::move(names.properties, std::back_inserter(into.properties));
        }
        spdlog::info("graph names: {} lists names for {} main graphs", document.plugin, parsed->size());
    }
    if (!projects.empty()) HookMainGraphs();
}
}
}
