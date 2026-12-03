// Clip twins (include/fusionframework/ClipSwap.h): a stage of the GetBindingForClipGenerator detour (ClipOverrides.cpp).
// A subgraph loads only the clips its behavior names, searched through its animation folders, so a twin is loaded here
// (BSResource, loose or BA2) and bound the way the kNVSE overrides are. Layouts read on OG 1.10.163 and AE 1.11.240
// (GetClipGeneratorBinding, its root-graph comparison and LoadAppropriateDataFunctor decompile alike on both).
#include "fusionframework/ClipSwap.h"
#include "fusionframework/Game.h"
#include "fusionframework/Task.h"
#include "../GameIDs.h"
#include "ClipOverrides.h"
#include "ClipSwapRules.h"

#include <atomic>
#include <chrono>
#include <future>
#include <mutex>
#include <set>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

namespace bridge::clipswap
{
    namespace
    {
        constexpr std::ptrdiff_t kProjectName = 0x360;    // BShkbAnimationGraph::ProjectName
        constexpr std::ptrdiff_t kSwapData = 0x3A0;       // BShkbAnimationGraph::pSwapData -> SubBehaviorA (BSTArray at +0)
        constexpr std::ptrdiff_t kSwapEntry = 72;         // sizeof(BehaviorGraphSwapData), pSharedData at +8
        constexpr std::ptrdiff_t kRootSubGraph = 0xC0;    // SharedBehaviorGraphData::pRootSubGraph
        constexpr std::ptrdiff_t kAnimationPaths = 0x138; // BSSubBehaviorGraphSingletonData::AnimationPathA (376) - SharedData (64)
        // The subgraph's event name -> id map (singleton +112): what OnLoadFinished converts its clips' annotations with
        // (OG 1.10.163 and AE 1.11.240). The project's map gave a subgraph clip other events' ids (reloadComplete fired
        // as jumpStartFromRun, in game 2026-12-02).
        constexpr std::ptrdiff_t kEventIds = 0x30;
        constexpr std::ptrdiff_t kContextBehavior = 0x10; // hkbContext::m_behavior
        constexpr std::ptrdiff_t kNodeUserData = 0x30;    // hkbNode::m_userData: a subgraph behavior's root subgraph
        constexpr std::ptrdiff_t kAnimationName = 0x90;   // hkbClipGenerator::m_animationName
        constexpr std::ptrdiff_t kClipBinding = 0xE8;     // hkbClipGenerator::m_binding, null once deactivated
        constexpr std::ptrdiff_t kClipLocalTime = 0x140;  // hkbClipGenerator::m_localTime

        template <class T>
        T At(const void* base, std::ptrdiff_t offset)
        {
            return *reinterpret_cast<const T*>(static_cast<const std::byte*>(base) + offset);
        }

        std::string Text(std::uintptr_t stringAndFlag)
        {
            const auto* text = reinterpret_cast<const char*>(stringAndFlag & ~std::uintptr_t{ 1 });
            return text ? text : "";
        }

        // hkaAnimation: m_duration +0x14, m_annotationTracks +0x28 (hkaAnnotationTrack: name, hkArray<{time, text}>).
        float Duration(const void* binding)
        {
            const auto* animation = binding ? At<const void*>(binding, 0x18) : nullptr;
            return animation ? At<float>(animation, 0x14) : 0.0F;
        }

        std::vector<std::string> Annotations(const void* binding)
        {
            std::vector<std::string> out;
            const auto* animation = binding ? At<const std::byte*>(binding, 0x18) : nullptr;
            const auto* tracks = animation ? At<const std::byte*>(animation, 0x28) : nullptr;
            const auto count = animation ? At<std::int32_t>(animation, 0x30) : 0;
            for (std::int32_t t = 0; tracks && t < count; ++t) {
                const auto* annotations = At<const std::byte*>(tracks + t * 24, 8);
                const auto size = At<std::int32_t>(tracks + t * 24, 16);
                for (std::int32_t a = 0; annotations && a < size; ++a) {
                    out.push_back(Text(At<std::uintptr_t>(annotations + a * 16, 8)));
                }
            }
            return out;
        }

        struct Rule
        {
            std::string suffix;
            std::vector<std::string> required;
        };

        // A file looked up through BSResource: absent, or there (a twin also loaded and bound).
        struct File
        {
            bool done{};
            bool exists{};
            void* binding{};  // hkaAnimationBinding, twins only
            float duration{};
            std::vector<std::string> annotations;
        };

        struct Played
        {
            const void* generator{};
            std::string stem;
            const void* binding{};  // hkaAnimationBinding the activation put on it
            bool twin{};
            float duration{};
        };

        std::shared_mutex mutex;  // everything below
        std::unordered_map<const void*, Rule> graphs;
        std::unordered_map<std::string, File> files;           // ClipFile paths
        std::unordered_map<std::string, void*> wrappers;       // project|twin -> hkbAnimationBindingWithTriggers
        std::unordered_map<const void*, std::vector<Played>> playing;
        std::vector<std::pair<std::string, bool>> wanted;      // (path, twin), not yet asked
        std::set<std::string> logged;

        std::mutex jobLock;  // game thread task against Set
        std::future<std::vector<std::pair<std::string, std::vector<char>>>> reading;
        std::vector<std::pair<std::string, bool>> inFlight;
        std::atomic_bool ticking;

        // Under the unique lock: asks for a file once.
        void Want(const std::string& path, bool twin)
        {
            if (files.try_emplace(path).second) {
                wanted.emplace_back(path, twin);
            }
        }

        struct Subgraph
        {
            const void* shared{};
            std::vector<std::string> folders;
        };

        std::vector<std::string> Folders(const void* shared)
        {
            std::vector<std::string> out;
            const auto* paths = static_cast<const std::byte*>(shared) + kAnimationPaths;
            const auto* data = At<const RE::BSFixedString*>(paths, 0);
            const auto size = At<std::uint32_t>(paths, 0x10);
            for (std::uint32_t i = 0; data && i < size && i < 64; ++i) {
                out.emplace_back(data[i].c_str() ? data[i].c_str() : "");
            }
            return out;
        }

        std::vector<Subgraph> Subgraphs(const void* graph)
        {
            std::vector<Subgraph> out;
            const auto* swap = At<const std::byte*>(graph, kSwapData);
            const auto* entries = swap ? At<const std::byte*>(swap, 0) : nullptr;
            const auto count = swap ? At<std::uint32_t>(swap, 0x10) : 0;
            for (std::uint32_t i = 0; entries && i < count; ++i) {
                if (const auto* shared = At<const void*>(entries + i * kSwapEntry, 8)) {
                    out.push_back({ shared, Folders(shared) });
                }
            }
            return out;
        }

        // The file a clip plays from: the first of the subgraph's folders that has it; null while unknown or nowhere.
        const std::string* Source(const std::vector<std::string>& folders, const std::string& stem, std::vector<std::string>& unknown)
        {
            for (const auto& folder : folders) {
                const auto path = ClipFile(folder, stem);
                const auto found = files.find(path);
                if (found == files.end() || !found->second.done) {
                    unknown.push_back(path);
                    return nullptr;
                }
                if (found->second.exists) {
                    return &found->first;
                }
            }
            return nullptr;
        }

        std::string TwinFile(const std::string& source, std::string_view suffix)
        {
            return source.substr(0, source.size() - 4) + Lower(suffix) + ".hkx";
        }

        // Game thread, every 100 ms while files are asked: existence and twin bytes read on a worker, twins bound here.
        void Tick()
        {
            const std::scoped_lock job(jobLock);
            if (reading.valid()) {
                if (reading.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
                    return;
                }
                auto results = reading.get();
                std::vector<std::pair<std::string, File>> done;
                for (std::size_t i = 0; i < results.size(); ++i) {
                    auto& [path, bytes] = results[i];
                    File file{ true, !bytes.empty() };
                    if (inFlight[i].second && file.exists) {
                        file.binding = bridge::clips::LoadBinding(path, bytes);
                        file.exists = file.binding != nullptr;
                        file.duration = Duration(file.binding);
                        file.annotations = Annotations(file.binding);
                        spdlog::info("ClipSwap: twin {} ({:.2f} s, {} annotations){}", path, file.duration, file.annotations.size(),
                            file.binding ? "" : " does not load");
                    }
                    done.emplace_back(path, std::move(file));
                }
                const std::unique_lock lock(mutex);
                std::set<std::string> suffixes;
                for (const auto& [graph, rule] : graphs) {
                    suffixes.insert(rule.suffix);
                }
                for (std::size_t i = 0; i < done.size(); ++i) {
                    auto& [path, file] = done[i];
                    // An original that is there: its twins are asked for at once, so the first activation finds them.
                    if (!inFlight[i].second && file.exists) {
                        for (const auto& suffix : suffixes) {
                            Want(TwinFile(path, suffix), true);
                        }
                    }
                    files.insert_or_assign(path, std::move(file));
                }
            }
            {
                const std::unique_lock lock(mutex);
                inFlight = std::move(wanted);
                wanted.clear();
            }
            if (inFlight.empty()) {
                return;
            }
            // shortcut: an original is read whole to learn it is there; BSResource has no cheaper test for a BA2 entry here.
            reading = std::async(std::launch::async, [asked = inFlight] {
                std::vector<std::pair<std::string, std::vector<char>>> out;
                for (const auto& [path, twin] : asked) {
                    auto bytes = bridge::clips::ReadFile("Meshes\\" + path);
                    if (!twin && !bytes.empty()) {
                        bytes.assign(1, 0);
                    }
                    out.emplace_back(path, std::move(bytes));
                }
                return out;
            });
        }

        void StartTicking()
        {
            if (!ticking.exchange(true)) {
                fusionframework::task::Every(std::chrono::milliseconds(100), [] { return true; }, Tick);
            }
        }

        // Under the unique lock: every clip of the graph's subgraphs asked for, its twin once the source is known.
        void Look(const void* graph, const Rule& rule)
        {
            for (const auto& subgraph : Subgraphs(graph)) {
                const auto& map = *reinterpret_cast<const RE::BSTHashMap<RE::BSFixedString, void*>*>(subgraph.shared);
                for (const auto& [name, binding] : map) {
                    std::vector<std::string> unknown;
                    const auto stem = Lower(name.c_str() ? name.c_str() : "");
                    if (const auto* source = Source(subgraph.folders, stem, unknown)) {
                        Want(TwinFile(*source, rule.suffix), true);
                    }
                    for (const auto& path : unknown) {
                        Want(path, false);
                    }
                }
            }
        }

        bool PlaysItself(const void* shared, const std::string& twinStem)
        {
            const auto& map = *reinterpret_cast<const RE::BSTHashMap<RE::BSFixedString, void*>*>(shared);
            return map.find(RE::BSFixedString(twinStem.c_str())) != map.end();
        }
    }

    void* Binding(void* self, void* context, void* clipGenerator)
    {
        static REL::Relocation<void* (*)(void*)> graphFromContext{ fusionframework::ids::AnimationBridge::GetGraphFromContext };
        auto* graph = context && clipGenerator ? graphFromContext(context) : nullptr;
        if (!graph) {
            return nullptr;
        }
        Rule rule;
        {
            const std::shared_lock lock(mutex);
            const auto found = graphs.find(graph);
            if (found == graphs.end()) {
                return nullptr;
            }
            rule = found->second;
        }
        const auto* behavior = At<const void*>(context, kContextBehavior);
        const auto* root = behavior ? At<const void*>(behavior, kNodeUserData) : nullptr;
        const auto stem = StemOf(Text(At<std::uintptr_t>(clipGenerator, kAnimationName)));
        const void* shared{};
        std::vector<std::string> folders;
        for (auto& subgraph : Subgraphs(graph)) {
            if (At<const void*>(subgraph.shared, kRootSubGraph) == root) {
                shared = subgraph.shared;
                folders = std::move(subgraph.folders);
            }
        }
        auto* original = bridge::clips::OriginalBinding(self, context, clipGenerator);
        void* result = original;
        const void* animationBinding = original ? At<const void*>(original, 0x10) : nullptr;
        bool twin = false;
        float duration = Duration(animationBinding);
        std::string twinPath;
        const File* file{};
        {
            const std::unique_lock lock(mutex);
            std::vector<std::string> unknown;
            const auto* source = shared ? Source(folders, stem, unknown) : nullptr;
            for (const auto& path : unknown) {
                Want(path, false);
            }
            if (source && !PlaysItself(shared, stem + Lower(rule.suffix))) {
                twinPath = TwinFile(*source, rule.suffix);
                if (const auto found = files.find(twinPath); found == files.end()) {
                    Want(twinPath, true);
                } else if (found->second.binding) {
                    file = &found->second;
                }
            }
        }
        if (file) {
            const auto missing = MissingEvent(Annotations(animationBinding), file->annotations, rule.required);
            if (!missing.empty()) {
                const std::unique_lock lock(mutex);
                if (logged.insert(twinPath).second) {
                    spdlog::warn("ClipSwap: {} lacks the {} its original has; the original plays", twinPath, missing);
                }
            } else {
                const char* project = reinterpret_cast<const RE::BSFixedString*>(static_cast<std::byte*>(graph) + kProjectName)->c_str();
                const auto key = std::format("{}|{}", shared, twinPath);
                void* wrapper{};
                {
                    const std::unique_lock lock(mutex);
                    auto& slot = wrappers[key];
                    if (!slot) {
                        slot = bridge::clips::Wrap(file->binding, const_cast<std::byte*>(static_cast<const std::byte*>(shared)) + kEventIds, twinPath, project);
                    }
                    wrapper = slot;
                    if (wrapper && logged.insert(key).second) {
                        spdlog::info("ClipSwap: graph {} ({}) plays {} for '{}'", static_cast<const void*>(graph), project ? project : "", twinPath, stem);
                    }
                }
                if (wrapper) {
                    bridge::clips::AddRef(wrapper);  // the caller owns the reference it gets back
                    if (original) {
                        bridge::clips::Release(original);
                    }
                    result = wrapper;
                    animationBinding = file->binding;
                    duration = file->duration;
                    twin = true;
                }
            }
        }
        {
            const std::unique_lock lock(mutex);
            if (graphs.contains(graph)) {
                auto& list = playing[graph];
                std::erase_if(list, [&](const Played& played) { return played.generator == clipGenerator || At<const void*>(played.generator, kClipBinding) != played.binding; });
                list.push_back({ clipGenerator, stem, animationBinding, twin, duration });
            }
        }
        // The original's reference passes to the caller when no twin replaced it.
        return result;
    }
}

namespace fusionframework::clipswap {
using namespace bridge::clipswap;

bool Set(const void* graph, std::string_view suffix, std::span<const std::string> required)
{
    if (!graph || !bridge::clips::InstallDetour()) {
        return false;
    }
    const std::unique_lock lock(mutex);
    if (suffix.empty()) {
        graphs.erase(graph);
        playing.erase(graph);
        return true;
    }
    auto& rule = graphs[graph];
    rule = { std::string(suffix), { required.begin(), required.end() } };
    Look(graph, rule);
    StartTicking();
    return true;
}

std::vector<std::string> Twins(const void* graph)
{
    std::vector<std::string> out;
    const std::unique_lock lock(mutex);
    const auto found = graphs.find(graph);
    if (found == graphs.end()) {
        return out;
    }
    // Subgraphs loaded since Set are looked at here too.
    Look(graph, found->second);
    for (const auto& subgraph : Subgraphs(graph)) {
        const auto& map = *reinterpret_cast<const RE::BSTHashMap<RE::BSFixedString, void*>*>(subgraph.shared);
        for (const auto& [name, binding] : map) {
            std::vector<std::string> unknown;
            const auto stem = Lower(name.c_str() ? name.c_str() : "");
            const auto* source = Source(subgraph.folders, stem, unknown);
            const auto twin = source ? files.find(TwinFile(*source, found->second.suffix)) : files.end();
            if (twin != files.end() && twin->second.binding && std::ranges::find(out, stem) == out.end()) {
                out.push_back(stem);
            }
        }
    }
    return out;
}

std::vector<Clip> Playing(const void* graph)
{
    std::vector<Clip> out;
    const std::shared_lock lock(mutex);
    const auto found = playing.find(graph);
    if (found == playing.end()) {
        return out;
    }
    for (const auto& played : found->second) {
        if (At<const void*>(played.generator, kClipBinding) == played.binding) {
            out.push_back({ played.generator, played.stem, played.twin, At<float>(played.generator, kClipLocalTime), played.duration });
        }
    }
    return out;
}

void SetLocalTime(const void* generator, float seconds)
{
    if (generator) {
        *reinterpret_cast<float*>(const_cast<std::byte*>(static_cast<const std::byte*>(generator)) + kClipLocalTime) = seconds;
    }
}
}
