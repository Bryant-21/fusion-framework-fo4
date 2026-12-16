#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "WorldStreaming.h"
#include "WorldStreamingRules.h"
#include "fusionframework/PlayerUpdate.h"

#include <RE/E/EXTERIOR_DATA.h>
#include <mutex>

namespace fusionfixes::streaming {
namespace {
using PriorityFn = unsigned (*)(RE::TES*, const RE::TESObjectCELL*, const RE::NiPoint3*);
using PrefetchFn = void (*)(RE::TESWorldSpace*, int, int, unsigned);
PriorityFn priorityOriginal{};
PrefetchFn prefetch{};

// Only the thread that updates the player may inspect the live grid in GetCellPriority.
thread_local Motion motion;
thread_local RE::TESWorldSpace* world{};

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
    if (!motion.Sample(position, delta) || !prefetch) return;
    const Cell queued{ tes->currentQueuedX, tes->currentQueuedY };
    if (std::abs(std::int64_t{ queued.x } - centre.x) > 1 || std::abs(std::int64_t{ queued.y } - centre.y) > 1) return;
    const auto next = motion.Next(centre, queued, static_cast<int>(grid->dimension / 2), !grid->queuedAttach.empty());
    if (!next) return;
    // The loader's own file prefetch, below normal near-cell priority. It neither creates a cell nor changes the grid.
    prefetch(world, next->x, next->y, 2);
    static std::once_flag first;
    std::call_once(first, [&] { spdlog::info("world streaming: requested cell data for {} {} ahead of grid {} {}", next->x, next->y, centre.x, centre.y); });
}
}

void Reset()
{
    world = nullptr;
    motion = {};
}

void Install(bool directional, bool predictive)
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
    if (priorityOriginal || prefetch) {
        fusionframework::player::OnUpdate(610, &Update);
        spdlog::info("world streaming: directional priority {}, predictive reads {}", priorityOriginal != nullptr, prefetch != nullptr);
    }
}
}
