#include "fusionframework/Game.h"

#include "MergedScenery.h"
#include "MergedSceneryRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace fusionfixes::mergedscenery {
    namespace {
        namespace ids = fusionframework::ids::MergedScenery;

        constexpr std::string_view kMeshes = "merged scenery";
        constexpr std::string_view kParts = "static collections";
        constexpr std::string_view kVisibility = "visibility files";

        template <class T>
        T& At(void* a_object, std::ptrdiff_t a_offset)
        {
            return *reinterpret_cast<T*>(static_cast<std::byte*>(a_object) + a_offset);
        }

        template <class Key>
        bool First(const Key& a_key)
        {
            static std::mutex lock;
            static std::unordered_set<Key> seen;
            std::scoped_lock guard(lock);
            return seen.insert(a_key).second;
        }

        // ---- A cell's merged meshes ----

        // BGSCombinedCellGeometryDB::LoadTask
        struct LoadedFile {
            void* model;
            RE::BSFixedString name;
            std::uint32_t nextBusy;
        };
        static_assert(sizeof(LoadedFile) == 0x18);
        constexpr std::ptrdiff_t kTaskFileCapacity = 0x88;  // the top bit: the files are stored in place
        constexpr std::ptrdiff_t kTaskFiles = 0x90;
        constexpr std::ptrdiff_t kTaskFileCount = 0xC0;
        constexpr std::ptrdiff_t kTaskKeys = 0x100;
        constexpr std::ptrdiff_t kTaskKeyCount = 0x110;
        constexpr std::ptrdiff_t kTaskCell = 0x134;

        // BSResource::Entry
        constexpr std::ptrdiff_t kEntryState = 0x0C;
        constexpr std::ptrdiff_t kEntryData = 0x20;

        using CreateData_t = void* (*)(void*);
        using CellFunction_t = void (*)(RE::TESObjectCELL*);
        CreateData_t g_createData = nullptr;
        CellFunction_t g_register = nullptr;
        CellFunction_t g_unregister = nullptr;

        void ReportMissing(std::uint32_t a_cell, std::span<const std::uint32_t> a_missing)
        {
            if (!First(a_cell))
                return;
            const auto* cell = RE::TESForm::GetFormByID<RE::TESObjectCELL>(a_cell);
            const auto* owner = cell ? cell->GetFile(0) : nullptr;
            const auto* last = cell ? cell->GetFile(-1) : nullptr;
            constexpr std::size_t kNamed = 4;
            std::string files;
            for (const auto key : a_missing.first(std::min(a_missing.size(), kNamed)))
                files += std::format("{}{:08X}_{:08X}_OC.NIF", files.empty() ? "" : ", ", a_cell & 0xFFFFFF, key);
            spdlog::warn("{}: cell {:08X} of {} lists {} merged mesh file(s) that do not exist ({}{}); they stay a gap. The last plugin that changes this "
                         "cell is {}",
                kMeshes, a_cell, owner ? owner->GetFilename() : "an unknown plugin", a_missing.size(), files, a_missing.size() > kNamed ? ", ..." : "",
                last ? last->GetFilename() : "unknown");
        }

        void* CreateData(void* a_task)
        {
            const auto fileCount = At<std::uint32_t>(a_task, kTaskFileCount);
            auto& keyCount = At<std::uint32_t>(a_task, kTaskKeyCount);
            // One file for each key and the collision file: nothing is missing.
            if (keyCount && fileCount != keyCount + 1) {
                const auto* files = At<std::uint32_t>(a_task, kTaskFileCapacity) & 0x80000000 ? &At<LoadedFile>(a_task, kTaskFiles) :
                                                                                               At<LoadedFile*>(a_task, kTaskFiles);
                std::vector<std::string_view> names;
                for (std::uint32_t i = 0; i < fileCount; ++i)
                    names.emplace_back(files[i].name);
                const std::span keys{ At<std::uint32_t*>(a_task, kTaskKeys), keyCount };
                // A cell without merged collision has no collision file, and then nothing is missing here either.
                if (const auto paired = PairKeys(keys, names); !paired.missing.empty()) {
                    ReportMissing(At<std::uint32_t>(a_task, kTaskCell), paired.missing);
                    std::ranges::copy(paired.present, keys.begin());
                    keyCount = static_cast<std::uint32_t>(paired.present.size());
                }
            }
            return g_createData(a_task);
        }

        using MeshMap = RE::BSTHashMap<std::uint32_t, RE::NiPointer<RE::NiNode>>;

        RE::NiNode* MeshBehindGap(const RE::TESObjectCELL& a_cell)
        {
            auto* entry = a_cell.loadedData->combinedGeometry;
            auto* data = entry ? At<void*>(entry, kEntryData) : nullptr;
            auto* extra = data && a_cell.extraList ? a_cell.extraList->GetByType(static_cast<RE::EXTRA_DATA_TYPE>(0xC5)) : nullptr;
            if (!extra)
                return nullptr;
            const auto& keys = At<RE::BSTArray<std::uint32_t>>(extra, 0x48);
            const auto& meshes = At<MeshMap>(data, 0x30);
            return FirstMeshBehindGap(std::span{ keys.data(), keys.size() }, [&](std::uint32_t a_key) {
                const auto found = meshes.find(a_key);
                return found != meshes.end() ? found->second.get() : nullptr;
            });
        }

        bool HasVisibilityId(RE::NiNode& a_node)
        {
            return (a_node.GetFlags() & 0x4000) != 0 && a_node.IsFadeNode();
        }

        void* CellVisibility()
        {
            static const REL::Relocation<void**> visibility{ ids::MultiCellVisibilityData };
            return *visibility;
        }

        struct Tested {
            std::mutex lock;
            std::unordered_map<const RE::TESObjectCELL*, std::vector<RE::NiPointer<RE::NiNode>>> cells;
        };

        // Never destroyed: the game's memory is gone before a static of this DLL would be.
        Tested& TestedShapes()
        {
            static auto& shapes = *new Tested;
            return shapes;
        }

        // The shapes behind a missing mesh give up the ids the game counted for them, which belong to other shapes, and are
        // tested against what hides them each frame, like everything that was not baked.
        void RegisterVisibility(RE::TESObjectCELL* a_cell)
        {
            auto* loaded = a_cell->loadedData;
            const bool before = loaded && loaded->combinedObjectsRegistered;
            g_register(a_cell);
            if (!loaded || before || !loaded->combinedObjectsRegistered)
                return;
            const auto* behind = MeshBehindGap(*a_cell);
            if (!behind)
                return;
            static const REL::Relocation<void (*)(std::uint32_t, RE::NiAVObject*)> setId{ ids::UpdateIDto3DMap };
            static const REL::Relocation<void (*)(void*, RE::NiAVObject*)> add{ ids::RegisterDynamicObject };
            const auto* place = a_cell->IsExterior() ? a_cell->cellData.exterior : nullptr;
            std::vector<RE::NiPointer<RE::NiNode>> shapes;
            std::uint32_t index = 0;
            bool reached = false;
            for (const auto& node : loaded->preCombined) {
                reached |= node.get() == behind;
                if (!HasVisibilityId(*node))
                    continue;
                const auto id = VisibilityId(place ? place->cellX : 0, place ? place->cellY : 0, index++);
                if (!reached)
                    continue;
                setId(id, nullptr);
                add(CellVisibility(), node.get());
                shapes.push_back(node);
            }
            if (shapes.empty())
                return;
            if (First(static_cast<const void*>(a_cell)))
                spdlog::info("{}: {} shapes of cell {:08X} behind a missing mesh are tested on their own", kMeshes, shapes.size(), a_cell->GetFormID());
            auto& tested = TestedShapes();
            std::scoped_lock guard(tested.lock);
            tested.cells[a_cell] = std::move(shapes);
        }

        void UnregisterVisibility(RE::TESObjectCELL* a_cell)
        {
            std::vector<RE::NiPointer<RE::NiNode>> shapes;
            {
                auto& tested = TestedShapes();
                std::scoped_lock guard(tested.lock);
                if (auto found = tested.cells.extract(a_cell))
                    shapes = std::move(found.mapped());
            }
            static const REL::Relocation<void (*)(void*, RE::NiAVObject*)> remove{ ids::UnregisterDynamicObject };
            for (const auto& node : shapes)
                remove(CellVisibility(), node.get());
            g_unregister(a_cell);
        }

        void InstallMeshes(bool a_og)
        {
            constexpr std::array<std::uint8_t, 10> createOg{ 0x40, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x58, 0x83, 0x3D };
            constexpr std::array<std::uint8_t, 10> createAe{ 0x40, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x3D };
            constexpr std::array<std::uint8_t, 15> add{ 0x40, 0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xF1, 0x48, 0x8B, 0xD1, 0x48, 0x8B, 0x0D };
            constexpr std::array<std::uint8_t, 13> removeOg{ 0x40, 0x55, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x81, 0xD0, 0x00, 0x00, 0x00 };
            constexpr std::array<std::uint8_t, 14> removeAe{ 0x40, 0x53, 0x56, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x8B, 0x99, 0xD0, 0x00, 0x00, 0x00 };
            const auto create = REL::Relocation<std::uintptr_t>{ ids::CreateCombinedData }.address();
            const auto registering = REL::Relocation<std::uintptr_t>{ ids::RegisterCombinedVisibility }.address();
            const auto unregistering = REL::Relocation<std::uintptr_t>{ ids::UnregisterCombinedVisibility }.address();
            if (!VerifySite(kMeshes, create, a_og ? createOg : createAe) || !VerifySite(kMeshes, registering, add) ||
                !VerifySite(kMeshes, unregistering, a_og ? std::span<const std::uint8_t>{ removeOg } : std::span<const std::uint8_t>{ removeAe }))
                return;
            const std::array hooks{
                fusionframework::hooks::Hook{ create, reinterpret_cast<void*>(&CreateData), reinterpret_cast<void**>(&g_createData) },
                fusionframework::hooks::Hook{ registering, reinterpret_cast<void*>(&RegisterVisibility), reinterpret_cast<void**>(&g_register) },
                fusionframework::hooks::Hook{ unregistering, reinterpret_cast<void*>(&UnregisterVisibility), reinterpret_cast<void**>(&g_unregister) },
            };
            if (fusionframework::hooks::Install(hooks, kMeshes))
                spdlog::info("{}: a missing merged mesh leaves a gap", kMeshes);
        }

        // ---- Static collections built from their parts ----

        // What a part without a model file gets: an entry with no model, which the game skips. It is given back like any other,
        // so the count starts high enough that the game never frees it.
        struct EmptyModel {
            std::byte head[kEntryState]{};
            std::atomic<std::uint32_t> state{ 0x30010000 };
            std::byte rest[0x40]{};
        };
        static_assert(offsetof(EmptyModel, state) == kEntryState);
        alignas(16) EmptyModel g_emptyModel;

        using Demand_t = std::int32_t (*)(const char*, void**, const void*);
        Demand_t g_demand = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_MergedScenery" };

        std::int32_t DemandPart(const char* a_file, void** a_model, const void* a_args)
        {
            const auto result = g_demand(a_file, a_model, a_args);
            if (!*a_model) {
                ++g_emptyModel.state;
                *a_model = &g_emptyModel;
                if (First(std::string{ a_file }))
                    spdlog::warn("{}: a part's model \"{}\" does not exist; the part is left out", kParts, a_file);
            }
            return result;
        }

        void InstallParts(bool a_og)
        {
            // Behind each call the game reads the model out of the answer: mov rax, [rbp+2F8h]; ...; mov reg, [rax+20h].
            constexpr std::array<std::uint8_t, 15> fullOg{ 0x48, 0x8B, 0x85, 0xF8, 0x02, 0x00, 0x00, 0x49, 0x83, 0xCF, 0xFF, 0x48, 0x8B, 0x78, 0x20 };
            constexpr std::array<std::uint8_t, 15> fullAe{ 0x48, 0x8B, 0x85, 0xF8, 0x02, 0x00, 0x00, 0x4C, 0x8D, 0x6B, 0xFF, 0x48, 0x8B, 0x78, 0x20 };
            constexpr std::array<std::uint8_t, 11> distant{ 0x48, 0x8B, 0x85, 0xF8, 0x02, 0x00, 0x00, 0x48, 0x8B, 0x48, 0x20 };
            const auto part = REL::Relocation<std::uintptr_t>{ ids::CollectionPart }.address();
            const auto demand = REL::Relocation<std::uintptr_t>{ ids::DemandModel }.address();
            const std::array sites{ part + (a_og ? 0xE7 : 0x103), part + (a_og ? 0x25B : 0x281) };
            if (!VerifySite(kParts, sites[0] + 5, a_og ? fullOg : fullAe) || !VerifySite(kParts, sites[1] + 5, distant))
                return;
            for (const auto site : sites) {
                if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, demand)) {
                    spdlog::warn("{} unchanged: the call at {:X} goes somewhere else", kParts, site);
                    return;
                }
            }
            g_demand = reinterpret_cast<Demand_t>(demand);
            g_trampoline.create(32);
            for (const auto site : sites)
                g_trampoline.write_call<5>(site, &DemandPart);
            spdlog::info("{}: a part without a model file is left out", kParts);
        }

        // ---- Visibility files ----

        using CreateVisibility_t = void (*)(void**, const char*, void*, void**);
        using CreateEntry_t = void (*)(void*, void**, const char*, void*, void*);
        using AttachCell_t = void (*)(RE::TESObjectCELL*, RE::NiNode*);
        CreateVisibility_t g_createVisibility = nullptr;
        CreateEntry_t g_createEntry = nullptr;
        CellFunction_t g_attachVisibility = nullptr;
        AttachCell_t g_attachCell = nullptr;

        void RefuseDamaged(void** a_stream, const char* a_name, void** a_out)
        {
            const auto* file = *a_out ? At<const std::uint8_t*>(*a_out, 0x08) : nullptr;
            if (!file)
                return;
            const auto* fault = VisibilityFileFault({ file, At<std::uint32_t>(*a_stream, 0x08) });
            if (!fault)
                return;
            const std::string name{ a_name ? a_name : "" };
            if (First(name))
                spdlog::warn("{}: \"{}\" is not used: {}. Its cell is drawn without it", kVisibility, name, fault);
            static const REL::Relocation<void (*)(void**, void*)> assign{ ids::AssignVisibility };
            assign(a_out, nullptr);
        }

        void CreateVisibility(void** a_stream, const char* a_name, void* a_args, void** a_out)
        {
            g_createVisibility(a_stream, a_name, a_args, a_out);
            RefuseDamaged(a_stream, a_name, a_out);
        }

        void CreateEntry(void* a_db, void** a_stream, const char* a_name, void* a_args, void* a_entry)
        {
            g_createEntry(a_db, a_stream, a_name, a_args, a_entry);
            RefuseDamaged(a_stream, a_name, &At<void*>(a_entry, kEntryData));
        }

        void DropDate(RE::TESObjectCELL* a_cell)
        {
            auto* entry = a_cell->visibilityData;
            if (!entry)
                return;
            const auto state = At<std::uint32_t>(entry, kEntryState) & 0x70000000;
            const bool loaded = state == 0x30000000 || state == 0x40000000;
            // What the game does for a cell whose file does not exist; it waits for the file as long as the cell has a date.
            if (loaded && !At<void*>(entry, kEntryData))
                a_cell->visCalcDate = 0;
        }

        void AttachVisibility(RE::TESObjectCELL* a_cell)
        {
            g_attachVisibility(a_cell);
            DropDate(a_cell);
        }

        void AttachCell(RE::TESObjectCELL* a_cell, RE::NiNode* a_root)
        {
            g_attachCell(a_cell, a_root);
            DropDate(a_cell);
        }

        void InstallVisibilityFiles(bool a_og)
        {
            constexpr std::array<std::uint8_t, 18> create{ 0x40, 0x53, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x65, 0x48, 0x8B, 0x04, 0x25, 0x58, 0x00,
                0x00, 0x00 };
            constexpr std::array<std::uint8_t, 20> attach{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x81, 0xEC, 0x40, 0x01, 0x00, 0x00, 0x48, 0x8B, 0x81,
                0xE0, 0x00, 0x00, 0x00 };
            constexpr std::array<std::uint8_t, 15> attachCell{ 0x48, 0x8B, 0xC4, 0x53, 0x41, 0x55, 0x41, 0x57, 0x48, 0x81, 0xEC, 0x80, 0x01, 0x00, 0x00 };
            const auto creating = REL::Relocation<std::uintptr_t>{ ids::CreateVisibility }.address();
            const auto attaching = REL::Relocation<std::uintptr_t>{ ids::AttachVisibility }.address();
            if (!VerifySite(kVisibility, creating, create) || !VerifySite(kVisibility, attaching, attach))
                return;
            std::vector<fusionframework::hooks::Hook> hooks{
                { attaching, reinterpret_cast<void*>(&AttachVisibility), reinterpret_cast<void**>(&g_attachVisibility) },
            };
            if (a_og) {
                hooks.push_back({ creating, reinterpret_cast<void*>(&CreateVisibility), reinterpret_cast<void**>(&g_createVisibility) });
            } else {
                // Later versions have their own copy of AttachVisibility in here; interiors and some exterior cells only pass this one.
                const auto cell = REL::Relocation<std::uintptr_t>{ ids::AttachCell }.address();
                if (!VerifySite(kVisibility, cell, attachCell))
                    return;
                hooks.push_back({ creating, reinterpret_cast<void*>(&CreateEntry), reinterpret_cast<void**>(&g_createEntry) });
                hooks.push_back({ cell, reinterpret_cast<void*>(&AttachCell), reinterpret_cast<void**>(&g_attachCell) });
            }
            if (fusionframework::hooks::Install(hooks, kVisibility))
                spdlog::info("{}: a damaged one is left out", kVisibility);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kMeshes);
        if (!og)
            return;
        InstallMeshes(*og);
        InstallParts(*og);
        InstallVisibilityFiles(*og);
    }
}
