#include "fusionframework/Game.h"

#include "LegacyFalloutFiles.h"
#include "LegacyTravelArrival.h"
#include "LegacyTravelRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fusionfixes::legacytravel {
    namespace {
        // FO3 and FNV finish a Travel as soon as the actor stands inside its radius. FO4's travel procedure does that
        // only in low process; in middle-high and high process it also waits for the actor's own path to complete,
        // so an actor whose path ends short of the marker (a doorway) stands inside the radius for ever and the
        // package never completes. "Use Soft Radius" only marks the pathing goal soft; it does not change arrival.
        // Both functions finish the node when bAtDestination is set and IAIWorldLocation::IsRefAt holds, so setting
        // it first for converted FO3/FNV packages gives the source games' arrival. Same code on 1.10.163, 1.11.221
        // and 1.11.240.
        struct IAIWorldLocation {
            struct Vtbl {
                void* slots[5];
                bool (*isRefAt)(const IAIWorldLocation*, RE::TESObjectREFR*);
            };
            const Vtbl* vtbl;
        };

        // A radius-0 destination is 100 units wide in FO3 (a setting FNV keeps), and an actor who has stopped inside it has arrived,
        // whatever stopped him. FO4 gives a marker or furniture 25: with the player standing on Dad's mark for the
        // birthday picture (FO3 CG02), Dad is stopped, waits and tries the same spot again for ever.
        // shortcut: a source radius of 1-25 reads 25 here too and gets the same 100; the package data would tell.
        constexpr float kFo4MarkRadius = 25.0F;
        constexpr float kLegacyMarkRadius = 100.0F;

        // BGSAIWorldLocationRefRadius; the exec state owns its copy.
        struct RefRadiusLocation : IAIWorldLocation {
            RE::ObjectRefHandle ref;
            float radius;
        };
        static_assert(offsetof(RefRadiusLocation, radius) == 0xC);

        std::uintptr_t g_refRadiusIsRefAt = 0;
        StalledActors g_stalled;

        struct TravelExecState {
            void* vtable;
            IAIWorldLocation* destination;
            void* packageLocation;
            void* request;
            bool newPackage;
            bool doneClothesChange;
            bool preferPreferredPath;
            bool atDestination;
        };
        static_assert(offsetof(TravelExecState, destination) == 0x8);
        static_assert(offsetof(TravelExecState, atDestination) == 0x23);

        struct ProcessParams {
            RE::Actor* actor;
            void* quest;
            void* packageData;
            RE::ActorPackage* actorPackage;
        };
        static_assert(offsetof(ProcessParams, actorPackage) == 0x18);

        struct ProcessContext {
            ProcessParams* params;
        };

        // OG returns nothing, AE a byte: the detour hands back whatever the original left in rax.
        using ProcessFn = std::uintptr_t (*)(TravelExecState*, ProcessContext*, bool);
        ProcessFn g_high = nullptr;
        ProcessFn g_middleHigh = nullptr;

        constexpr std::array<std::uint8_t, 10> kEntryOg{ 0x44, 0x88, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10 };
        constexpr std::array<std::uint8_t, 11> kHighEntryAe{ 0x4C, 0x8B, 0xDC, 0x45, 0x88, 0x43, 0x18, 0x49, 0x89, 0x53, 0x10 };

        // Filled once at kGameDataReady, before any package runs; read-only afterwards (AI runs on several threads).
        std::vector<const RE::TESFile*> g_legacyFiles;

        bool StoppedNearMark(IAIWorldLocation* a_destination, const RE::Actor* a_actor, const RE::TESForm* a_package)
        {
            if (reinterpret_cast<std::uintptr_t>(a_destination->vtbl->isRefAt) != g_refRadiusIsRefAt)
                return false;
            auto* mark = static_cast<RefRadiusLocation*>(a_destination);
            const auto ref = mark->radius <= kFo4MarkRadius ? mark->ref.get() : nullptr;
            if (!ref)
                return false;
            const auto left = ref->GetPosition() - a_actor->GetPosition();
            const float distance = std::hypot(left.x, left.y);
            if (distance > kLegacyMarkRadius ||
                !g_stalled.Stalled(a_actor->GetFormID(), a_package->GetFormID(), distance, StalledActors::Clock::now()))
                return false;
            mark->radius = kLegacyMarkRadius;  // the engine asks IsRefAt again before it finishes the node
            static std::atomic<RE::TESFormID> logged = 0;
            if (logged.exchange(a_package->GetFormID()) != a_package->GetFormID())
                spdlog::info("legacy travel arrival: {:08X} stopped {:.0f} units from its mark and has arrived, package {:08X}",
                    a_actor->GetFormID(), distance, a_package->GetFormID());
            return true;
        }

        void ArriveInsideRadius(TravelExecState* a_state, ProcessContext* a_context)
        {
            if (a_state->atDestination || !a_state->destination || !a_context || !a_context->params)
                return;
            const auto* params = a_context->params;
            const auto* package = params->actorPackage ? params->actorPackage->package : nullptr;
            const auto* file = package ? package->GetFile(0) : nullptr;
            if (!file || !params->actor || std::ranges::find(g_legacyFiles, file) == g_legacyFiles.end())
                return;
            if (a_state->destination->vtbl->isRefAt(a_state->destination, params->actor) ||
                (StoppedNearMark(a_state->destination, params->actor, package) &&
                    a_state->destination->vtbl->isRefAt(a_state->destination, params->actor)))
                a_state->atDestination = true;
        }

        std::uintptr_t ProcessHigh(TravelExecState* a_state, ProcessContext* a_context, bool a_rideHorse)
        {
            ArriveInsideRadius(a_state, a_context);
            return g_high(a_state, a_context, a_rideHorse);
        }

        std::uintptr_t ProcessMiddleHigh(TravelExecState* a_state, ProcessContext* a_context, bool a_rideHorse)
        {
            ArriveInsideRadius(a_state, a_context);
            return g_middleHigh(a_state, a_context, a_rideHorse);
        }
    }

    void Install()
    {
        g_legacyFiles = LoadedFiles(IsLegacyFallout);
        if (g_legacyFiles.empty())
            return;

        const auto runtime = VerifiedRuntime("legacy travel arrival");
        if (!runtime)
            return;
        namespace ids = fusionframework::ids::TravelArrival;
        const auto high = REL::Relocation<std::uintptr_t>{ ids::ProcessHigh }.address();
        const auto middleHigh = REL::Relocation<std::uintptr_t>{ ids::ProcessMiddleHigh }.address();
        const bool sites = *runtime ? VerifySite("legacy travel arrival", high, kEntryOg)
                                    : VerifySite("legacy travel arrival", high, kHighEntryAe);
        if (!sites || !VerifySite("legacy travel arrival", middleHigh, kEntryOg))
            return;
        g_refRadiusIsRefAt = REL::Relocation<std::uintptr_t>{ ids::RefRadiusIsRefAt }.address();
        const std::array hooks{
            fusionframework::hooks::Hook{ high, reinterpret_cast<void*>(&ProcessHigh), reinterpret_cast<void**>(&g_high) },
            fusionframework::hooks::Hook{ middleHigh, reinterpret_cast<void*>(&ProcessMiddleHigh),
                reinterpret_cast<void**>(&g_middleHigh) },
        };
        if (!fusionframework::hooks::Install(hooks, "legacy travel arrival"))
            return;
        spdlog::info("legacy travel arrival installed: Travel packages from {} FO3/FNV plugins finish inside their radius",
            g_legacyFiles.size());
    }
}
