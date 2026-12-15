#include "fusionframework/Game.h"

#include "LegacyFalloutFiles.h"
#include "LegacyLoadDoors.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <algorithm>

namespace fusionfixes::legacyloaddoors {
    namespace {
        // Oblivion, FO3 and FNV never swing a door an actor takes to another cell: it plays its sound and the load
        // starts. FO4 runs the model's Open animation on those too; its own load doors, like Skyrim's, have models that
        // only open a crack. The older games use one base and model for both kinds, so the swing showed the void behind
        // the wall. Activate plays a load door's sound itself, after this call.
        using HandleActivateFn = void (*)(RE::TESObjectREFR*, RE::TESObjectREFR*);
        HandleActivateFn g_handleActivate = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_LegacyLoadDoors" };

        // Filled once at kGameDataReady, before any door is used; read-only afterwards.
        std::vector<const RE::TESFile*> g_legacyFiles;

        void HandleActivate(RE::TESObjectREFR* a_door, RE::TESObjectREFR* a_activator)
        {
            if (a_door && a_activator && a_activator->IsActor() && a_door->extraList &&
                a_door->extraList->HasType(RE::EXTRA_DATA_TYPE::kTeleport) &&
                std::ranges::contains(g_legacyFiles, a_door->GetFile(0)))
                return;
            g_handleActivate(a_door, a_activator);
        }
    }

    void Install()
    {
        g_legacyFiles = LoadedFiles(IsLegacyWorld);
        if (g_legacyFiles.empty())
            return;
        const auto og = VerifiedRuntime("legacy load doors");
        if (!og)
            return;
        using namespace fusionframework::ids::LegacyLoadDoors;
        const auto site = REL::Relocation<std::uintptr_t>{ DoorActivate }.address() +
                          (*og ? kHandleActivateCallOffsetOg : kHandleActivateCallOffsetAe);
        const auto target = REL::Relocation<std::uintptr_t>{ OpenCloseHandleActivate }.address();
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
            spdlog::warn("legacy load doors unchanged: TESObjectDOOR::Activate call site does not call HandleActivate");
            return;
        }
        g_trampoline.create(16);
        g_handleActivate = reinterpret_cast<HandleActivateFn>(g_trampoline.write_call<5>(site, &HandleActivate));
        spdlog::info("legacy load doors installed: load doors from {} Oblivion/FO3/FNV plugins stay shut when used", g_legacyFiles.size());
    }
}
