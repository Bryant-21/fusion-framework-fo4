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
        // HandleActivate is also the only way to HandleOpenFinish, which fades and teleports the player (an NPC is
        // moved by Activate itself), so the fix runs HandleOpenFinish at once, as FO4 does for a door with no Open
        // animation, and skips the HandleActivate call in it: on a shut door that call would open it.
        using HandleActivateFn = void (*)(RE::TESObjectREFR*, RE::TESObjectREFR*);
        HandleActivateFn g_handleActivate = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_LegacyLoadDoors" };

        // Filled once at kGameDataReady, before any door is used; read-only afterwards.
        std::vector<const RE::TESFile*> g_legacyFiles;

        // Only the fix's own HandleOpenFinish call skips the close: the end of an Open animation a script started
        // still closes the door.
        thread_local const RE::TESObjectREFR* t_finishing = nullptr;

        RE::TESObjectDOOR* LegacyLoadDoor(RE::TESObjectREFR* a_door, RE::TESObjectREFR* a_activator)
        {
            if (!a_door || !a_activator || !a_activator->IsActor() || !a_door->extraList ||
                !a_door->extraList->HasType(RE::EXTRA_DATA_TYPE::kTeleport) ||
                !std::ranges::contains(g_legacyFiles, a_door->GetFile(0)))
                return nullptr;
            auto* base = a_door->GetObjectReference();
            return base ? base->As<RE::TESObjectDOOR>() : nullptr;
        }

        void ActivateDoor(RE::TESObjectREFR* a_door, RE::TESObjectREFR* a_activator)
        {
            auto* door = LegacyLoadDoor(a_door, a_activator);
            if (!door) {
                g_handleActivate(a_door, a_activator);
                return;
            }
            t_finishing = a_door;
            static_cast<RE::BGSOpenCloseForm*>(door)->HandleOpenFinish(a_door, a_activator);
            t_finishing = nullptr;
        }

        void CloseAfterOpenFinish(RE::TESObjectREFR* a_door, RE::TESObjectREFR* a_activator)
        {
            if (a_door != t_finishing)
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
        const auto activateSite = REL::Relocation<std::uintptr_t>{ DoorActivate }.address() +
                                  (*og ? kHandleActivateCallOffsetOg : kHandleActivateCallOffsetAe);
        const auto finishSite = REL::Relocation<std::uintptr_t>{ DoorHandleOpenFinish }.address() + kCloseCallOffset;
        const auto target = REL::Relocation<std::uintptr_t>{ OpenCloseHandleActivate }.address();
        // Both or neither: without the second, the fix's own HandleOpenFinish call would swing the door open.
        for (const auto [site, name] : { std::pair{ activateSite, "Activate" }, std::pair{ finishSite, "HandleOpenFinish" } }) {
            if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
                spdlog::warn("legacy load doors unchanged: TESObjectDOOR::{} call site does not call HandleActivate", name);
                return;
            }
        }
        g_trampoline.create(32);
        g_handleActivate = reinterpret_cast<HandleActivateFn>(g_trampoline.write_call<5>(activateSite, &ActivateDoor));
        g_trampoline.write_call<5>(finishSite, &CloseAfterOpenFinish);
        spdlog::info("legacy load doors installed: load doors from {} Oblivion/FO3/FNV plugins stay shut and still teleport", g_legacyFiles.size());
    }
}
