#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "WorldStreaming.h"
#include "WorldStreamingRules.h"
#include "fusionframework/PlayerUpdate.h"

#include <RE/E/EXTERIOR_DATA.h>
#include <RE/S/Setting.h>
#include <RE/T/TESFile.h>
#include <REL/Trampoline.h>
#include <atomic>
#include <mutex>

namespace fusionfixes::streaming {
namespace {
using PriorityFn = unsigned (*)(RE::TES*, const RE::TESObjectCELL*, const RE::NiPoint3*);
using PrefetchFn = void (*)(RE::TESWorldSpace*, int, int, unsigned);
using CellFn = RE::TESObjectCELL* (*)(RE::TESWorldSpace*, unsigned);
using GeometryFn = unsigned (*)(unsigned, std::int16_t, std::int16_t, RE::TESWorldSpace*, void**, unsigned);
using FilenameFn = void (*)(const RE::TESObjectCELL*, char*, unsigned);
using VisibilityFn = unsigned (*)(const char*, void**, unsigned);
using AssignFn = void** (*)(void**, void*);
using Load3DFn = RE::NiNode* (*)(RE::TESObjectCELL*);
PriorityFn priorityOriginal{};
PrefetchFn prefetch{};
CellFn getCell{};
GeometryFn preload{};
FilenameFn filename{};
VisibilityFn requestVisibility{};
AssignFn assignVisibility{};
Load3DFn load3D{};
REL::Trampoline visibilityHook{ "FusionFixes_PredictiveVisibility" };
std::atomic<std::uint64_t> pendingVisibility{};

// Only the thread that updates the player may inspect the live grid in GetCellPriority.
thread_local Motion motion;
thread_local RE::TESWorldSpace* world{};
thread_local std::optional<Cell> target;
thread_local void* visibility{};

void WarmVisibility(const RE::TESObjectCELL* cell, Cell at, void*& handle, bool onLoader)
{
    // QueueVisibilityData writes the cell's handle and can invalidate its visibility date on a miss.
    if (cell->visibilityData) return;
    char path[260]{};
    filename(cell, path, sizeof(path));
    if (!path[0]) return;
    requestVisibility(path, &handle, 1);
    if (handle) {
        static std::once_flag first;
        std::call_once(first, [&] { spdlog::info("world streaming: requested visibility for {} {} on {}", at.x, at.y,
            onLoader ? "cell loader" : "player update"); });
    }
}

RE::NiNode* LoadPredictedCell(RE::TESObjectCELL* cell)
{
    void* handle{};
    auto pending = pendingVisibility.load(std::memory_order_relaxed);
    if (pending && cell->IsExterior() && cell->cellData.exterior && cell->worldSpace && cell != cell->worldSpace->skyCell) {
        const Cell at{ cell->cellData.exterior->cellX, cell->cellData.exterior->cellY };
        if (pending == VisibilityKey(cell->worldSpace->GetFormID(), at) &&
            pendingVisibility.compare_exchange_strong(pending, 0, std::memory_order_relaxed)) {
            const auto* file = cell->GetFile();
            if (file && file->flags.all(RE::TESFile::RecordFlag::kMaster)) WarmVisibility(cell, at, handle, true);
        }
    }
    auto* node = load3D(cell);
    if (handle) assignVisibility(&handle, nullptr);
    return node;
}

void PredictGeometry(std::optional<Cell> next)
{
    if (target == next) return;
    pendingVisibility.store(0, std::memory_order_relaxed);
    if (visibility) assignVisibility(&visibility, nullptr);
    target = next;
    if (!next) return;

    const auto [x, y] = *next;
    const auto key = VisibilityKey(world->GetFormID(), *next);
    const auto* cell = getCell(world, static_cast<unsigned>(key));
    if (cell && (cell == world->skyCell || cell->IsInterior() || cell->worldSpace != world ||
        cell->cellState != RE::TESObjectCELL::CELL_STATE::kNotLoaded)) return;
    // Match CellLoaderTask's exclusion of plugin overrides and PreloadCellsOnPath's low priority.
    const auto* file = cell ? cell->GetFile() : nullptr;
    if (file && !file->flags.all(RE::TESFile::RecordFlag::kMaster)) return;
    static const auto* combined = RE::GetINISetting("bUseCombinedObjects:General");
    static const auto* culled = RE::GetINISetting("bUsePreCulledObjects:Display");
    if (combined && !combined->GetBinary()) return;
    // Unvisited exterior records can be absent until the loader resolves the real visibility root.
    if (culled && culled->GetBinary()) {
        if (cell && file) WarmVisibility(cell, *next, visibility, false);
        else pendingVisibility.store(key, std::memory_order_relaxed);
    }
    void* task{};
    preload(world->GetFormID(), static_cast<std::int16_t>(x), static_cast<std::int16_t>(y), world, &task, 5);
    if (task) {
        ReleaseTask(task);
        static std::once_flag first;
        std::call_once(first, [&] { spdlog::info("world streaming: requested geometry for {} {}", x, y); });
    }
}

void InstallGeometry(bool og)
{
    using namespace fusionframework::ids::WorldStreaming;
    const auto lookup = REL::Relocation<std::uintptr_t>{ GetCellFromKey }.address();
    const auto geometry = REL::Relocation<std::uintptr_t>{ RequestPreload }.address();
    const auto path = REL::Relocation<std::uintptr_t>{ GetVisibilityFilename }.address();
    const auto request = REL::Relocation<std::uintptr_t>{ RequestVisibility }.address();
    const auto assign = REL::Relocation<std::uintptr_t>{ AssignVisibility }.address();
    const auto site = REL::Relocation<std::uintptr_t>{ LoadExterior }.address() + (og ? 0x6A : 0x7F);
    const auto load = REL::Relocation<std::uintptr_t>{ LoadCell3D }.address();
    using Bytes = std::array<std::uint8_t, 13>;
    constexpr Bytes ogGeometry{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x55, 0x57, 0x41 };
    constexpr Bytes aeGeometry{ 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D };
    constexpr Bytes ogRequest{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x81, 0xEC, 0x40, 1, 0, 0 };
    constexpr Bytes aeRequest{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x55, 0x56, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x70 };
    constexpr auto name = "predictive geometry";
    if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, load)) {
        spdlog::warn("{} unchanged: exterior Load3D call differs", name);
        return;
    }
    if (!VerifySite(name, lookup, Bytes{ 0x48, 0x89, 0x5C, 0x24, 8, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74 }) ||
        !VerifySite(name, geometry, og ? ogGeometry : aeGeometry) ||
        !VerifySite(name, path, Bytes{ 0x48, 0x85, 0xD2, 0x0F, 0x84, 0x84, 0, 0, 0, 0x48, 0x89, 0x5C, 0x24 }) ||
        !VerifySite(name, request, og ? ogRequest : aeRequest) ||
        !VerifySite(name, assign, Bytes{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x39 })) return;
    getCell = reinterpret_cast<CellFn>(lookup);
    preload = reinterpret_cast<GeometryFn>(geometry);
    filename = reinterpret_cast<FilenameFn>(path);
    requestVisibility = reinterpret_cast<VisibilityFn>(request);
    assignVisibility = reinterpret_cast<AssignFn>(assign);
    load3D = reinterpret_cast<Load3DFn>(load);
    visibilityHook.create(32);
    visibilityHook.write_call<5>(site, &LoadPredictedCell);
}

unsigned GetCellPriority(RE::TES* tes, const RE::TESObjectCELL* cell, const RE::NiPoint3* from)
{
    const auto normal = priorityOriginal(tes, cell, from);
    if (normal < 2 || normal > 4 || from || !world || tes->worldSpace != world || tes->interiorCell || !tes->gridCells || !cell ||
        cell->IsInterior() || cell->worldSpace != world || cell == world->skyCell || !cell->cellData.exterior) return normal;
    const auto& at = *cell->cellData.exterior;
    const auto dx = std::int64_t{ at.cellX } - tes->currentGridX, dy = std::int64_t{ at.cellY } - tes->currentGridY;
    if (std::max(std::abs(dx), std::abs(dy)) > tes->gridCells->dimension / 2) return normal;
    const auto priority = motion.Priority(static_cast<int>(dx), static_cast<int>(dy), normal);
    if (priority != normal) {
        static std::once_flag first;
        std::call_once(first, [&] { spdlog::info("world streaming: raised loading priority of cell {} {} from {} to {}", at.cellX, at.cellY, normal, priority); });
    }
    return priority;
}

void Update(RE::PlayerCharacter* player, float delta)
{
    const auto* tes = RE::TES::GetSingleton();
    const auto* grid = tes ? tes->gridCells : nullptr;
    const auto* cell = player ? player->GetParentCell() : nullptr;
    const auto* ui = RE::UI::GetSingleton();
    if (!grid || tes->interiorCell || !tes->worldSpace || !cell || cell->IsInterior() || cell->worldSpace != tes->worldSpace ||
        delta <= 0 || !ui || ui->GameIsPaused()) return Reset();
    const auto& at = player->data.location;
    const Point position{ at.x / 4096.0F, at.y / 4096.0F };
    const Cell centre{ tes->currentGridX, tes->currentGridY };
    if (!(std::abs(position.x - (centre.x + 0.5F)) <= 1.5F && std::abs(position.y - (centre.y + 0.5F)) <= 1.5F)) return Reset();
    if (world != tes->worldSpace) {
        Reset();
        world = tes->worldSpace;
    }
    if (!motion.Sample(position, delta)) {
        if (motion.elapsed == 0 && target) PredictGeometry({});
        return;
    }
    if (!prefetch && !preload) return;
    const Cell queued{ tes->currentQueuedX, tes->currentQueuedY };
    if (std::abs(std::int64_t{ queued.x } - centre.x) > 1 || std::abs(std::int64_t{ queued.y } - centre.y) > 1)
        return PredictGeometry({});
    const int radius = static_cast<int>(grid->dimension / 2);
    if (preload) PredictGeometry(motion.GeometryTarget(centre, queued, radius, target));
    if (!prefetch) return;
    const auto next = motion.Next(centre, queued, radius, !grid->queuedAttach.empty());
    if (!next) return;
    // The loader's own file prefetch, below normal near-cell priority. It neither creates a cell nor changes the grid.
    prefetch(world, next->x, next->y, 2);
    static std::once_flag first;
    std::call_once(first, [&] { spdlog::info("world streaming: requested cell data for {} {} ahead of grid {} {}", next->x, next->y, centre.x, centre.y); });
}
}

void Reset()
{
    PredictGeometry({});
    world = nullptr;
    motion = {};
}

void Install(bool directional, bool predictive, bool geometry)
{
    const auto runtime = VerifiedRuntime("world streaming");
    if (!runtime) return;
    if (directional) {
        constexpr std::array<std::uint8_t, 10> og{ 0x48, 0x83, 0xEC, 0x28, 0x4C, 0x8B, 0xDA, 0x48, 0x85, 0xD2 };
        constexpr std::array<std::uint8_t, 10> ae{ 0x48, 0x83, 0xEC, 0x28, 0x4D, 0x8B, 0xD0, 0x4C, 0x8B, 0xDA };
        const auto entry = REL::Relocation<std::uintptr_t>{ fusionframework::ids::WorldStreaming::GetCellPriority }.address();
        if (VerifySite("directional loading priority", entry, *runtime ? og : ae))
            fusionframework::hooks::Install(fusionframework::hooks::Hook{ entry, reinterpret_cast<void*>(&GetCellPriority),
                reinterpret_cast<void**>(&priorityOriginal) }, "directional loading priority");
    }
    if (predictive) {
        constexpr std::array<std::uint8_t, 10> bytes{ 0x48, 0x89, 0x6C, 0x24, 0x18, 0x57, 0x41, 0x54, 0x41, 0x55 };
        const auto entry = REL::Relocation<std::uintptr_t>{ fusionframework::ids::WorldStreaming::PrefetchCellData }.address();
        if (VerifySite("predictive cell loading", entry, bytes)) prefetch = reinterpret_cast<PrefetchFn>(entry);
    }
    if (geometry) InstallGeometry(*runtime);
    if (priorityOriginal || prefetch || preload) {
        fusionframework::player::OnUpdate(610, &Update);
        spdlog::info("world streaming: directional priority {}, predictive reads {}, predictive geometry {}",
            priorityOriginal != nullptr, prefetch != nullptr, preload != nullptr);
    }
}
}
