#include "fusionframework/Game.h"

#include "StuckLod.h"
#include "StuckLodRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"
#include "fusionframework/PlayerUpdate.h"

#include <atomic>

namespace fusionfixes::stucklod {
    namespace {
        using ExteriorBufferSize_t = std::uint32_t (*)(const RE::TES*);
        ExteriorBufferSize_t g_exteriorBufferSize = nullptr;

        std::atomic_bool g_reset{};
        WaitTracker g_tracker;
        // Played time: a menu, the map or a loading screen stops the player's updates, and nothing loads for them to wait for.
        double g_playedMs = 0;
        std::uint64_t g_nextScanMs = 0;

        void Scan(const RE::TES& a_tes, std::uint64_t a_nowMs)
        {
            const auto size = g_exteriorBufferSize(&a_tes);
            for (std::uint32_t i = 0; i < size; ++i) {
                auto* cell = a_tes.exteriorBuffer[i];
                auto* data = cell && cell->IsAttached() ? cell->loadedData : nullptr;
                if (!data)
                    continue;
                std::atomic_ref fadeIn(data->visibleDistantFadeInTime);
                if (!g_tracker.Observe(reinterpret_cast<std::uintptr_t>(data), reinterpret_cast<std::uintptr_t>(cell),
                        IsWaiting(fadeIn.load()), a_nowMs))
                    continue;
                // What TESObjectCELL::SkipVisibleDistantFadeForLoadedCells does for every cell at a loading screen.
                const auto leaked = std::atomic_ref(data->queuedDistantRefCount).exchange(0);
                fadeIn.store(0);
                spdlog::info("stuck LOD: cell {:08X} waited {} s for {} queued distant ref(s); its LOD may hide now",
                    cell->GetFormID(), kStuckAfterMs / 1000, leaked);
            }
            g_tracker.EndScan();
        }

        void Tick(RE::PlayerCharacter*, float a_delta)
        {
            g_playedMs += a_delta * 1000.0;
            const auto now = static_cast<std::uint64_t>(g_playedMs);
            if (now < g_nextScanMs)
                return;
            g_nextScanMs = now + kScanIntervalMs;
            const auto* tes = RE::TES::GetSingleton();
            if (g_reset.exchange(false) || !tes || tes->interiorCell || !tes->exteriorBuffer) {
                g_tracker.Clear();
                return;
            }
            Scan(*tes, now);
        }
    }

    void Install()
    {
        if (!VerifiedRuntime("stuck LOD"))
            return;
        g_exteriorBufferSize = reinterpret_cast<ExteriorBufferSize_t>(
            REL::Relocation<std::uintptr_t>{ fusionframework::ids::StuckLod::ExteriorBufferSize }.address());
        fusionframework::player::BeforeUpdate(0, &Tick);
        spdlog::info("stuck LOD fix installed");
    }

    void Reset() { g_reset = true; }
}
