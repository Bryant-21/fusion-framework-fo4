// kNVSE-style clip overrides and plays for graph actors (docs/animation-bridge.md "Clip overrides"). The tables come from
// the converter; the override itself is a detour of AnimationFileManagerSingleton::GetBindingForClipGeneratorImpl, the
// call every hkbClipGenerator makes for its animation binding, installed on the first enabled override only.
#include "fusionframework/Game.h"
#include "fusionframework/AnimationBridgeAPI.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Task.h"
#include "../GameIDs.h"
#include "ClipOverrides.h"
#include "ClipOverridesPure.h"

#include <MinHook.h>
#undef ERROR

#include <atomic>
#include <chrono>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <intrin.h>
#include <future>
#include <mutex>
#include <random>
#include <set>
#include <shared_mutex>
#include <sstream>
#include <unordered_map>

namespace bridge::clips
{
    namespace
    {
        namespace ids = fusionframework::ids::AnimationBridge;

        struct GraphOwner
        {
            Identity identity;
            bool firstPerson{};
        };

        std::shared_mutex mutex;  // everything below; the detour only reads
        std::vector<ClipEntry> table;
        Registry registry;
        std::unordered_map<const void*, GraphOwner> graphs;  // BShkbAnimationGraph* of the actors overrides name
        std::unordered_map<std::string, void*> bindings;     // clip -> hkaAnimationBinding*, null = failed
        // project|clip -> hkbAnimationBindingWithTriggers*: trigger event ids are the behavior project's own
        std::unordered_map<std::string, void*> wrappers;
        std::unordered_map<std::string, std::vector<TextKey>> editedKeys;
        std::deque<std::string> keyStrings;  // GetClipTextKeys values, kept for the session
        std::unordered_map<std::string, RE::TESIdleForm*> idles;
        std::optional<std::size_t> firstPersonGraph;  // the player's 1P index in its two-graph manager

        std::mutex logMutex;
        std::set<std::pair<std::uint32_t, std::string>> logged;

        std::atomic_bool refreshing;
        void* (*originalGetBinding)(void*, void*, void*){};

        std::string Lower(std::string_view text) { return NormalizePath(text); }
    }

    // hkReferencedObject::m_memSizeAndRefCount (+8): refcount in the low 16 bits, counted only with a memory size.
    void AddRef(void* object)
    {
        auto* word = reinterpret_cast<volatile long*>(static_cast<std::byte*>(object) + 8);
        for (long old = *word; (old >> 16) != 0; old = *word) {
            if (_InterlockedCompareExchange(word, (old & static_cast<long>(0xFFFF0000)) | ((old + 1) & 0xFFFF), old) == old) {
                return;
            }
        }
    }

    // Only for a reference something else still holds (the subgraph's own bindings): it never deletes.
    void Release(void* object)
    {
        auto* word = reinterpret_cast<volatile long*>(static_cast<std::byte*>(object) + 8);
        for (long old = *word; (old >> 16) != 0 && (old & 0xFFFF) > 1; old = *word) {
            if (_InterlockedCompareExchange(word, (old & static_cast<long>(0xFFFF0000)) | ((old - 1) & 0xFFFF), old) == old) {
                return;
            }
        }
    }

    void* OriginalBinding(void* self, void* context, void* clipGenerator)
    {
        return originalGetBinding(self, context, clipGenerator);
    }

    namespace
    {
        std::string ClipName(const void* clipGenerator)
        {
            // hkbClipGenerator::m_animationName (hkStringPtr, low bit a flag): 0x90 on OG and AE (AE
            // GetBindingForClipGeneratorImpl reads clip + 144).
            const auto raw = *reinterpret_cast<const std::uintptr_t*>(static_cast<const std::byte*>(clipGenerator) + 0x90) & ~std::uintptr_t{ 1 };
            if (!raw) {
                return {};
            }
            std::string_view name(reinterpret_cast<const char*>(raw));
            name = name.substr(name.find_last_of("\\/") == std::string_view::npos ? 0 : name.find_last_of("\\/") + 1);
            return Lower(name.substr(0, name.rfind('.')));
        }

        // The equipped weapon's stack facts a condition reads: its condition (percent, 100 without one) and which of its FNV
        // mod slots (the converter's attach parents 0-2) hold a loose-mod OMOD.
        struct StackFacts
        {
            double health{ 100.0 };
            std::uint32_t slots{};
        };

        StackFacts EquippedStack(RE::Actor& actor, RE::TESObjectWEAP* weapon)
        {
            StackFacts facts;
            auto* list = weapon ? actor.inventoryList : nullptr;
            if (!list) {
                return facts;
            }
            const RE::BSAutoReadLock lock(list->rwLock);
            for (const auto& item : list->data) {
                if (item.object != weapon) {
                    continue;
                }
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                    if (!stack->IsEquipped() || !stack->extra) {
                        continue;
                    }
                    if (stack->extra->HasType(RE::EXTRA_DATA_TYPE::kHealth)) {
                        facts.health = stack->extra->GetHealthPerc() * 100.0;
                    }
                    const auto* instance = stack->extra->GetByType<RE::BGSObjectInstanceExtra>();
                    if (instance && instance->values) {
                        const auto& loose = RE::BGSMod::Attachment::GetAllLooseMods();
                        const auto slots = std::min<std::uint32_t>(weapon->attachParents.size, 3);
                        for (const auto& index : instance->GetIndexData()) {
                            auto* form = index.disabled ? nullptr : RE::TESForm::GetFormByID(index.objectID);
                            const auto* mod = form ? form->As<RE::BGSMod::Attachment::Mod>() : nullptr;
                            if (!mod || loose.find(mod) == loose.end()) {
                                continue;
                            }
                            for (std::uint32_t s = 0; s < slots; ++s) {
                                if (mod->attachPoint.keywordIndex == weapon->attachParents.array[s].keywordIndex) {
                                    facts.slots |= 1U << s;
                                }
                            }
                        }
                    }
                    return facts;
                }
            }
            return facts;
        }

        // A condition clause's value for the actor whose clip generator asks, read now (kNVSE asks when it picks the clip).
        double ClauseValue(const Clause& clause, RE::Actor* actor, const Identity& identity, std::optional<StackFacts>& stack)
        {
            if (clause.fn == "creature") {
                return identity.human ? 0.0 : 1.0;
            }
            if (clause.fn == "random") {
                static thread_local std::minstd_rand roll{ std::random_device{}() };
                return static_cast<double>(roll() % 100);
            }
            if (clause.fn == "perk") {
                RE::Actor* who = clause.player ? RE::PlayerCharacter::GetSingleton() : actor;
                auto* perk = RE::TESForm::GetFormByID<RE::BGSPerk>(clause.formID);
                return who && perk && who->GetPerkRank(perk) > 0 ? 1.0 : 0.0;
            }
            if (!actor) {
                return 0.0;
            }
            if (clause.fn == "ammo") {
                return static_cast<double>(actor->GetCurrentAmmoCount(RE::BGSEquipIndex{ 0 }));
            }
            if (!stack) {
                stack = EquippedStack(*actor, RE::TESForm::GetFormByID<RE::TESObjectWEAP>(identity.weapon));
            }
            if (clause.fn == "health") {
                return stack->health;
            }
            if (clause.fn == "mod_slots") {
                return std::ranges::any_of(clause.slots, [&](int slot) { return slot >= 0 && slot < 3 && ((stack->slots >> slot) & 1U); }) ? 1.0 : 0.0;
            }
            return 0.0;
        }

    }

    void* Wrap(void* binding, void* eventIds, const std::string& clip, const char* project)
    {
        auto* wrapper = static_cast<std::byte*>(_aligned_malloc(0x30, 16));
        std::memset(wrapper, 0, 0x30);
        static REL::Relocation<void* (*)(void*)> construct{ ids::BindingWithTriggersCtor };
        construct(wrapper);
        AddRef(binding);
        *reinterpret_cast<void**>(wrapper + 0x10) = binding;
        static REL::Relocation<void (*)(void*, void*, const char*, const char*)> convert{ ids::ConvertAnimationAnnotations };
        convert(eventIds, wrapper, clip.c_str(), project);
        return wrapper;
    }

    namespace
    {
        void* OverrideBinding(void* context, void* clipGenerator)
        {
            static REL::Relocation<void* (*)(void*)> graphFromContext{ ids::GetGraphFromContext };
            auto* graph = context && clipGenerator ? static_cast<std::byte*>(graphFromContext(context)) : nullptr;
            // BShkbAnimationGraph::pProjectDBData (+0x370) and ProjectName (+0x360, GetProjectNameImpl), OG and AE
            auto* projectData = graph ? *reinterpret_cast<void**>(graph + 0x370) : nullptr;
            if (!projectData) {
                return nullptr;
            }
            const char* project = reinterpret_cast<const RE::BSFixedString*>(graph + 0x360)->c_str();
            const auto name = ClipName(clipGenerator);
            void* binding{};
            void* animation{};
            std::string key;
            GraphOwner owner;
            const ClipEntry* entry{};
            {
                const std::shared_lock lock(mutex);
                const auto found = graphs.find(graph);
                if (found == graphs.end()) {
                    return nullptr;
                }
                owner = found->second;
                auto* actor = RE::TESForm::GetFormByID<RE::Actor>(owner.identity.actor);
                std::optional<StackFacts> stack;
                entry = registry.Match(table, owner.identity, owner.firstPerson, name, [&](const Condition& condition) {
                    return Holds(condition, [&](const Clause& clause) { return ClauseValue(clause, actor, owner.identity, stack); });
                });
                if (!entry) {
                    return nullptr;
                }
                const auto loaded = bindings.find(entry->clip);
                if (loaded == bindings.end() || !loaded->second) {
                    return nullptr;
                }
                animation = loaded->second;
                key = std::string(project) + "|" + entry->clip;
                if (const auto wrapped = wrappers.find(key); wrapped != wrappers.end()) {
                    binding = wrapped->second;
                }
            }
            if (!binding) {
                const std::unique_lock lock(mutex);
                auto& slot = wrappers[key];
                if (!slot) {
                    slot = Wrap(animation, static_cast<std::byte*>(projectData) + 0xA8, entry->clip, project);  // ProjectDBData event name -> id map
                }
                binding = slot;
            }
            AddRef(binding);  // the caller owns the reference it gets back, as with the subgraph's own bindings
            const std::lock_guard lock(logMutex);
            if (logged.emplace(owner.identity.actor, name + "|" + entry->clip).second) {
                spdlog::info("AnimationBridge: {:08X} {}: clip '{}' plays override {} ({})", owner.identity.actor, owner.firstPerson ? "1P" : "3P", name, entry->clip,
                    entry->source);
            }
            return binding;
        }

        void* GetBinding(void* self, void* context, void* clipGenerator)
        {
            if (auto* binding = OverrideBinding(context, clipGenerator)) {
                return binding;
            }
            if (auto* binding = clipswap::Binding(self, context, clipGenerator)) {
                return binding;
            }
            return originalGetBinding(self, context, clipGenerator);
        }

        std::vector<char> ReadClip(const std::string& clip)
        {
            auto bytes = ReadFile("Meshes\\" + clip);
            if (bytes.empty()) {
                spdlog::warn("AnimationBridge: kNVSE clip {} is missing", clip);
            }
            return bytes;
        }
    }

    std::vector<char> ReadFile(const std::string& path)
    {
        std::vector<char> bytes;
        RE::BSResourceNiBinaryStream stream(path.c_str());
        if (!stream) {
            return bytes;
        }
        for (std::array<char, 65536> chunk{};;) {
            const auto read = stream.DoRead(chunk.data(), chunk.size());
            if (read == 0) {
                break;
            }
            bytes.insert(bytes.end(), chunk.data(), chunk.data() + read);
        }
        return bytes;
    }

    void* LoadBinding(const std::string& clip, const std::vector<char>& bytes)
    {
        if (bytes.empty()) {
            return nullptr;
        }
        struct LoadOptions
        {
            std::uint64_t flags{};
            void* classRegistry{};
            void* typeRegistry{};
        } options;
        static REL::Relocation<void* (*)(const void*, int, void*, LoadOptions*)> loadOnHeap{ ids::LoadOnHeap };
        auto* resource = loadOnHeap(bytes.data(), static_cast<int>(bytes.size()), nullptr, &options);
        if (!resource) {
            spdlog::warn("AnimationBridge: clip {} does not load", clip);
            return nullptr;
        }
        // hkObjectResource::getContentsPointer (vfunc 7) with no type name: the top-level hkRootLevelContainer. The
        // resource is kept for the session (the binding points into it).
        using contents_t = void* (*)(void*, const char*, const void*);
        auto* root = (*reinterpret_cast<contents_t**>(resource))[7](resource, nullptr, nullptr);
        struct Array
        {
            std::byte* data;
            std::int32_t size;
            std::int32_t capacity;
        };
        const auto* variants = static_cast<const Array*>(root);
        void* binding{};
        for (std::int32_t i = 0; variants && i < variants->size && !binding; ++i) {
            // NamedVariant: name, className (hkStringPtr), variant; hkaAnimationContainer::m_bindings at +0x30.
            const auto* entry = variants->data + i * 24;
            const auto className = *reinterpret_cast<const std::uintptr_t*>(entry + 8) & ~std::uintptr_t{ 1 };
            auto* object = *reinterpret_cast<std::byte* const*>(entry + 16);
            if (className && object && std::strcmp(reinterpret_cast<const char*>(className), "hkaAnimationContainer") == 0) {
                const auto* containerBindings = reinterpret_cast<const Array*>(object + 0x30);
                binding = containerBindings->size > 0 ? *reinterpret_cast<void**>(containerBindings->data) : nullptr;
            }
        }
        if (!binding) {
            spdlog::warn("AnimationBridge: clip {} has no animation binding", clip);
            return nullptr;
        }
        return binding;
    }

    namespace
    {
        RE::TESObjectWEAP* EquippedWeapon(RE::Actor& actor)
        {
            auto* process = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
            if (process) {
                for (const auto& equipped : process->equippedItems) {
                    if (auto* weapon = equipped.item.object ? equipped.item.object->As<RE::TESObjectWEAP>() : nullptr) {
                        return weapon;
                    }
                }
            }
            return nullptr;
        }

        std::string PluginOf(const RE::TESForm* form)
        {
            const auto* file = form ? form->GetFile(0) : nullptr;
            return file ? NormalizePath(file->GetFilename()) : std::string{};
        }

        Identity IdentityOf(RE::Actor& actor)
        {
            auto* weapon = EquippedWeapon(actor);
            auto* base = actor.GetNPC();
            auto* race = actor.race;
            Identity identity{ actor.GetFormID(), weapon ? weapon->GetFormID() : 0, base ? base->GetFormID() : 0, race ? race->GetFormID() : 0,
                { PluginOf(&actor), PluginOf(weapon), PluginOf(base), PluginOf(race) } };
            identity.female = actor.GetSex() == RE::SEX::kFemale;
            // shortcut: kNVSE's "human" is the player or an NPC (not an FNV creature); converted creatures are NPCs too, so
            // the player's race stands for human here.
            auto* player = RE::PlayerCharacter::GetSingleton();
            identity.human = &actor == player || (player && race && race == player->race);
            if (const auto* values = RE::ActorValue::GetSingleton(); values && values->leftMobiltyCondition && values->rightMobilityCondition) {
                identity.hurt = actor.GetActorValue(*values->leftMobiltyCondition) <= 0.0F || actor.GetActorValue(*values->rightMobilityCondition) <= 0.0F;
            }
            return identity;
        }

        // A file override's form; a form list stands for each of its forms (kNVSE ForEachForm).
        void FormsOf(RE::TESForm* form, std::vector<std::uint32_t>& out, int depth = 0)
        {
            if (!form || depth > 8) {
                return;
            }
            if (auto* list = form->As<RE::BGSListForm>()) {
                for (auto* member : list->arrayOfForms) {
                    FormsOf(member, out, depth + 1);
                }
                return;
            }
            out.push_back(form->GetFormID());
        }

        // Game thread, every 250 ms while overrides exist: which graphs belong to which actor and view, the equipped weapon,
        // and the bindings the enabled overrides need (loaded here so the detour never reads a file).
        std::unordered_map<std::string, std::future<std::vector<char>>> reading;  // game thread only

        void Refresh()
        {
            std::vector<std::uint32_t> actors{ 0x14 };
            std::vector<std::string> wanted;
            bool everyActor = false;
            {
                const std::shared_lock lock(mutex);
                for (const auto& entry : registry.Entries()) {
                    // a form that is no reference (a weapon, base, race), a plugin or everyone can match any loaded actor
                    auto* ref = entry.scope == Scope::Form ? RE::TESForm::GetFormByID<RE::Actor>(entry.form) : nullptr;
                    if (!ref) {
                        everyActor = true;
                    } else if (std::ranges::find(actors, entry.form) == actors.end()) {
                        actors.push_back(entry.form);
                    }
                    for (const auto& clip : table) {
                        if (clip.source == entry.source && clip.firstPerson == entry.firstPerson && !bindings.contains(clip.clip)) {
                            wanted.push_back(clip.clip);
                        }
                    }
                }
            }
            if (auto* lists = everyActor ? RE::ProcessLists::GetSingleton() : nullptr) {
                for (const auto& handle : lists->highActorHandles) {
                    if (const auto actor = handle.get(); actor && std::ranges::find(actors, actor->GetFormID()) == actors.end()) {
                        actors.push_back(actor->GetFormID());
                    }
                }
            }
            std::vector<std::pair<std::string, void*>> loaded;
            // The file read runs on a worker; a clip is bound on the first tick after its read is done.
            for (const auto& clip : wanted) {
                if (std::ranges::find(loaded, clip, &std::pair<std::string, void*>::first) != loaded.end()) {
                    continue;
                }
                auto [read, added] = reading.try_emplace(clip);
                if (added) {
                    read->second = std::async(std::launch::async, ReadClip, clip);
                }
                if (read->second.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
                    loaded.emplace_back(clip, LoadBinding(clip, read->second.get()));
                    reading.erase(read);
                }
            }
            auto* camera = RE::PlayerCamera::GetSingleton();
            const bool firstPersonView = camera && camera->QCameraEquals(RE::CameraStates::kFirstPerson);
            std::unordered_map<const void*, GraphOwner> fresh;
            std::optional<std::size_t> firstIndex;
            for (const auto id : actors) {
                auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
                RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
                if (!actor || !actor->GetAnimationGraphManagerImpl(manager) || !manager) {
                    continue;
                }
                const auto identity = IdentityOf(*actor);
                const auto count = manager->graph.size();
                // PlayerCharacter::SwitchBehaviorGraph toggles a two-graph manager between its 3P and 1P graphs.
                if (id == 0x14 && count == 2 && firstPersonView) {
                    firstIndex = manager->activeGraph;
                }
                for (std::size_t i = 0; i < count; ++i) {
                    const auto first = id == 0x14 && count == 2 && i == (firstIndex ? *firstIndex : firstPersonGraph.value_or(1));
                    fresh.insert_or_assign(manager->graph[static_cast<std::uint32_t>(i)].get(), GraphOwner{ identity, first });
                }
            }
            const std::unique_lock lock(mutex);
            if (firstIndex && firstPersonGraph != firstIndex) {
                firstPersonGraph = firstIndex;
                spdlog::info("AnimationBridge: player 1P graph is index {}", *firstIndex);
            }
            graphs = std::move(fresh);
            for (auto& [clip, binding] : loaded) {
                bindings.try_emplace(clip, binding);
            }
        }

        void InstallHook()
        {
            if (InstallDetour() && !refreshing.exchange(true)) {
                spdlog::info("AnimationBridge: kNVSE clip overrides on");
                fusionframework::task::Every(std::chrono::milliseconds(250), [] { return true; }, Refresh);
            }
        }

        RE::TESIdleForm* IdleFor(const ClipEntry& entry)
        {
            if (const auto found = idles.find(entry.clip); found != idles.end()) {
                return found->second;
            }
            auto* factory = RE::IFormFactory::GetFormFactories()[std::to_underlying(RE::ENUM_FORM_ID::kIDLE)];
            auto* idle = factory ? static_cast<RE::TESIdleForm*>(factory->DoCreate()) : nullptr;
            if (idle) {
                // The converter's human dynamic idles: the human root graph's dyn_Activation plays the IDLE's clip file.
                idle->behaviorGraphName = "Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx";
                idle->animEventName = "dyn_Activation";
                idle->animFileName = entry.clip.c_str();
                idle->data.flags = 1;
            }
            idles.emplace(entry.clip, idle);
            return idle;
        }

        const std::vector<TextKey>* KeysFor(const std::string& source)
        {
            if (const auto edited = editedKeys.find(source); edited != editedKeys.end()) {
                return &edited->second;
            }
            const auto clip = std::ranges::find(table, source, &ClipEntry::source);
            return clip == table.end() ? nullptr : &clip->textKeys;
        }
    }

    bool InstallDetour()
    {
        static const bool installed = [] {
            if (const auto runtime = REX::FModule::GetExecutingModule().GetFileVersion();
                runtime != F4SE::RUNTIME_1_10_163 && runtime != F4SE::RUNTIME_1_11_240) {
                spdlog::warn("AnimationBridge: runtime {} unsupported; clip overrides and twins stay off", runtime.string());
                return false;
            }
            const auto status = MH_Initialize();
            auto* address = reinterpret_cast<void*>(REL::Relocation<std::uintptr_t>{ ids::GetBindingForClipGenerator }.address());
            if ((status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) ||
                MH_CreateHook(address, reinterpret_cast<void*>(GetBinding), reinterpret_cast<void**>(&originalGetBinding)) != MH_OK ||
                MH_EnableHook(address) != MH_OK) {
                spdlog::error("AnimationBridge: Cannot install the GetBindingForClipGenerator hook; clip overrides and twins stay off");
                return false;
            }
            spdlog::info("AnimationBridge: GetBindingForClipGenerator hooked");
            return true;
        }();
        return installed;
    }

    void LoadTables()
    {
        const std::filesystem::path folder("Data/F4SE/Plugins/FusionFramework/AnimationBridge/kNVSE");
        std::error_code error;
        if (!std::filesystem::is_directory(folder, error)) {
            return;
        }
        const auto loadedPlugin = [&](std::string_view name) {
            const auto* plugin = fusionframework::forms::LoadedFile(name);
            return plugin && plugin->compileIndex != 0xFF;
        };
        std::vector<ClipEntry> loaded;
        std::vector<FileOverride> files;
        for (const auto& file : std::filesystem::directory_iterator(folder, error)) {
            if (Lower(file.path().extension().string()) != ".json") {
                continue;
            }
            try {
                std::ifstream input(file.path(), std::ios::binary);
                std::stringstream text;
                text << input.rdbuf();
                auto parsed = ParseTable(text.str());
                if (!loadedPlugin(parsed.plugin)) {
                    continue;
                }
                spdlog::info("AnimationBridge: kNVSE clips {}: {} clips and {} AnimGroupOverride sets for {}", file.path().filename().string(),
                    parsed.clips.size(), parsed.files.size(), parsed.plugin);
                std::ranges::move(parsed.clips, std::back_inserter(loaded));
                std::ranges::move(parsed.files, std::back_inserter(files));
            } catch (const std::exception& what) {
                spdlog::warn("AnimationBridge: kNVSE clips {}: {}", file.path().filename().string(), what.what());
            }
        }
        std::size_t registered = 0;
        std::size_t conditional = 0;
        {
            const std::unique_lock lock(mutex);
            table = std::move(loaded);
            for (const auto& entry : files) {
                std::shared_ptr<const Condition> when;
                if (!entry.condition.empty()) {
                    if (!entry.when) {
                        spdlog::info("AnimationBridge: AnimGroupOverride {} stays off: its condition is not converted ({})", entry.origin, entry.condition);
                        continue;
                    }
                    auto condition = *entry.when;
                    bool resolved = true;
                    for (auto& clause : condition) {
                        if (clause.fn != "perk") {
                            continue;
                        }
                        const auto colon = clause.form.find(':');
                        const auto* form = colon == std::string::npos ? nullptr :
                            fusionframework::forms::LookupForm(static_cast<RE::TESFormID>(std::strtoul(clause.form.substr(0, colon).c_str(), nullptr, 16)), clause.form.substr(colon + 1));
                        clause.formID = form ? form->GetFormID() : 0;
                        resolved = resolved && form;
                    }
                    if (!resolved) {
                        spdlog::info("AnimationBridge: AnimGroupOverride {} stays off: a form of its condition is not loaded ({})", entry.origin, entry.condition);
                        continue;
                    }
                    when = std::make_shared<const Condition>(std::move(condition));
                    ++conditional;
                }
                if (!entry.required.empty() && !loadedPlugin(entry.required)) {
                    continue;
                }
                std::vector<Override> keys;
                if (entry.scope == Scope::Form) {
                    std::vector<std::uint32_t> forms;
                    if (const auto colon = entry.form.find(':'); colon != std::string::npos) {
                        const auto local = static_cast<RE::TESFormID>(std::strtoul(entry.form.substr(0, colon).c_str(), nullptr, 16));
                        FormsOf(fusionframework::forms::LookupForm(local, entry.form.substr(colon + 1)), forms);
                    }
                    if (forms.empty()) {
                        spdlog::info("AnimationBridge: AnimGroupOverride {}: form {} is not loaded", entry.origin, entry.form);
                    }
                    for (const auto form : forms) {
                        keys.push_back({ Scope::Form, form, {}, false, {} });
                    }
                } else {
                    keys.push_back({ entry.scope, 0, entry.plugin, false, {} });
                }
                for (auto key : keys) {
                    for (const auto& [source, firstPerson] : entry.sources) {
                        key.firstPerson = firstPerson;
                        key.source = source;
                        key.when = when;
                        registry.Set(key, true);
                        ++registered;
                    }
                }
            }
        }
        if (registered) {
            spdlog::info("AnimationBridge: {} AnimGroupOverride KFs registered, {} sets with a condition", registered, conditional);
            InstallHook();
        }
    }

    bool SetOverride(void* actor, void* weapon, int firstPerson, const char* path, bool enable)
    {
        if (!path || firstPerson < 0 || firstPerson > 1) {
            return false;
        }
        const auto actorId = actor ? static_cast<RE::Actor*>(actor)->GetFormID() : 0;
        const auto weaponId = weapon ? static_cast<RE::TESForm*>(weapon)->GetFormID() : 0;
        // kNVSE: a reference's override, a weapon's (SetWeaponAnimationPath), or everyone's
        const auto scopeForm = actorId ? actorId : weaponId;
        bool any = false;
        {
            const std::unique_lock lock(mutex);
            for (const auto* clip : Resolve(table, path, firstPerson == 1)) {
                registry.Set({ scopeForm ? Scope::Form : Scope::Everyone, scopeForm, {}, firstPerson == 1, clip->source }, enable);
                any = true;
            }
        }
        if (!any) {
            spdlog::info("AnimationBridge: {:08X}: kNVSE path '{}' ({}) names no converted clip", actorId, path, firstPerson ? "1P" : "3P");
            return false;
        }
        if (enable) {
            InstallHook();
        }
        return true;
    }

    bool Play(void* target, const char* path, int firstPerson)
    {
        auto* actor = static_cast<RE::Actor*>(target);
        if (!actor || !path) {
            return false;
        }
        // shortcut: the player's 1P view has no dynamic idle route; a 1P clip plays through the 3P human graph's
        // dyn_Activation, so it shows only in third person.
        RE::TESIdleForm* idle{};
        {
            const std::unique_lock lock(mutex);
            if (const auto* entry = ResolvePlay(table, path, firstPerson == 1)) {
                idle = IdleFor(*entry);
            }
        }
        auto* process = actor->currentProcess;
        using SetupSpecialIdle = bool (*)(RE::AIProcess*, RE::Actor&, RE::DEFAULT_OBJECT, RE::TESIdleForm*, bool, RE::TESObjectREFR*);
        static REL::Relocation<SetupSpecialIdle> setupSpecialIdle{ ids::SetupSpecialIdle };
        const auto played = idle && process && setupSpecialIdle(process, *actor, RE::DEFAULT_OBJECT::kActionIdle, idle, true, nullptr);
        spdlog::info("AnimationBridge: {:08X}: kNVSE play '{}' {}", actor->GetFormID(), path, played ? "started" : idle ? "refused" : "names no converted clip");
        return played;
    }

    void* CreateIdle(const char* path, int firstPerson)
    {
        if (!path) {
            return nullptr;
        }
        const std::unique_lock lock(mutex);
        const auto* entry = ResolvePlay(table, path, firstPerson == 1);
        return entry ? IdleFor(*entry) : nullptr;
    }

    int GetSources(const char** sources, int capacity)
    {
        // the table is filled once at kGameDataReady, so its strings outlive the call
        const std::shared_lock lock(mutex);
        std::vector<const char*> unique;
        for (const auto& clip : table) {
            if (std::ranges::none_of(unique, [&](const char* known) { return clip.source == known; })) {
                unique.push_back(clip.source.c_str());
            }
        }
        for (int i = 0; sources && i < std::min(capacity, static_cast<int>(unique.size())); ++i) {
            sources[i] = unique[static_cast<std::size_t>(i)];
        }
        return static_cast<int>(unique.size());
    }

    int CopyOverrides(void* from, void* to)
    {
        const auto fromId = from ? static_cast<RE::TESForm*>(from)->GetFormID() : 0;
        const auto toId = to ? static_cast<RE::TESForm*>(to)->GetFormID() : 0;
        if (!fromId || !toId || fromId == toId) {
            return 0;
        }
        int copied = 0;
        {
            const std::unique_lock lock(mutex);
            const auto entries = registry.Entries();
            for (auto entry : entries) {
                if (entry.scope == Scope::Form && entry.form == fromId) {
                    entry.form = toId;
                    registry.Set(entry, true);
                    ++copied;
                }
            }
        }
        spdlog::info("AnimationBridge: kNVSE overrides of {:08X} copied to {:08X}: {}", fromId, toId, copied);
        return copied;
    }

    int GetTextKeys(const char* path, float* times, const char** values, int capacity)
    {
        if (!path) {
            return -1;
        }
        const auto source = NormalizePath(path);
        const std::unique_lock lock(mutex);
        const auto* keys = KeysFor(source);
        if (!keys) {
            return -1;
        }
        const auto count = static_cast<int>(keys->size());
        for (int i = 0; i < std::min(count, capacity); ++i) {
            if (times) {
                times[i] = (*keys)[i].time;
            }
            if (values) {
                values[i] = keyStrings.emplace_back((*keys)[i].value).c_str();
            }
        }
        return count;
    }

    bool SetTextKeys(const char* path, const float* times, const char* const* values, int count)
    {
        if (!path || count < 0 || (count && (!times || !values))) {
            return false;
        }
        const auto source = NormalizePath(path);
        std::vector<TextKey> keys;
        for (int i = 0; i < count; ++i) {
            keys.push_back({ times[i], values[i] ? values[i] : "" });
        }
        const std::unique_lock lock(mutex);
        if (!KeysFor(source)) {
            return false;
        }
        // shortcut: the edit answers GetClipTextKeys only; in game the clip's converted FO4 annotations fire, not these keys.
        editedKeys.insert_or_assign(source, std::move(keys));
        return true;
    }
}
