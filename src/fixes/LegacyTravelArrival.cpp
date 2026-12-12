#include "fusionframework/Game.h"
#include "fusionframework/WorldStyle.h"

#include "LegacyTravelArrival.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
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

        struct TravelExecState {
            void* vtable;
            const IAIWorldLocation* destination;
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

        void ArriveInsideRadius(TravelExecState* a_state, ProcessContext* a_context)
        {
            if (a_state->atDestination || !a_state->destination || !a_context || !a_context->params)
                return;
            const auto* params = a_context->params;
            const auto* package = params->actorPackage ? params->actorPackage->package : nullptr;
            const auto* file = package ? package->GetFile(0) : nullptr;
            if (!file || !params->actor || std::ranges::find(g_legacyFiles, file) == g_legacyFiles.end())
                return;
            if (a_state->destination->vtbl->isRefAt(a_state->destination, params->actor))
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

        bool IsFalloutLegacyFile(const RE::TESFile& a_file)
        {
            std::vector<std::string_view> masters;
            for (std::uint32_t i = 0; i < a_file.masterCount && a_file.masterPtrs; ++i)
                if (const auto* master = a_file.masterPtrs[i]) masters.push_back(master->GetFilename());
            return fusionui::gamestyle::WorldStyleOf(a_file.GetFilename(), masters) == "fnv";
        }
    }

    void Install()
    {
        const auto* data = RE::TESDataHandler::GetSingleton();
        if (!data)
            return;
        const auto collect = [](const RE::BSTArray<RE::TESFile*>& a_files) {
            for (const auto* file : a_files)
                if (file && IsFalloutLegacyFile(*file))
                    g_legacyFiles.push_back(file);
        };
        collect(data->compiledFileCollection.files);
        collect(data->compiledFileCollection.smallFiles);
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
