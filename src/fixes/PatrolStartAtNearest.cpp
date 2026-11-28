#include "fusionframework/Game.h"

#include "PatrolStartAtNearest.h"
#include "PatchRuntime.h"
#include "PatrolNearestRules.h"
#include "../GameIDs.h"

#include <array>
#include <cstddef>
#include <vector>

namespace fusionfixes::patrol {
    namespace {
        // PatrolActorPackageData::StartAtNearestPoint walks the patrol points but takes the position it measures
        // from the current point once, before the loop, so every pass measures the same point and the current one
        // (the path start, which Init has just set) always wins: "Start At Nearest?" never moves a patrol. Same code
        // on 1.10.155 (PDB), 1.10.163, 1.11.221 and 1.11.240; docs/fixes/patrol-start-at-nearest.md.
        struct PatrolActorPackageData {
            void* vtable;
            std::uint32_t state;
            float timeAtReference;
            RE::ActorHandle actor;
            RE::BSTArray<RE::ObjectRefHandle> references;
            std::uint32_t loopAroundIndex;
            bool circularArray;
            bool patrolForward;
            std::uint32_t currentReference;
        };
        static_assert(offsetof(PatrolActorPackageData, actor) == 0x10);
        static_assert(offsetof(PatrolActorPackageData, references) == 0x18);
        static_assert(offsetof(PatrolActorPackageData, loopAroundIndex) == 0x30);
        static_assert(offsetof(PatrolActorPackageData, patrolForward) == 0x35);
        static_assert(offsetof(PatrolActorPackageData, currentReference) == 0x38);

        constexpr std::array<std::uint8_t, 10> kEntryOg{ 0x44, 0x88, 0x4C, 0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10 };
        constexpr std::array<std::uint8_t, 10> kEntryAe{ 0x44, 0x88, 0x4C, 0x24, 0x20, 0x44, 0x88, 0x44, 0x24, 0x18 };

        void* g_original = nullptr;

        // A cell for an interior, else its worldspace: the engine only compares points in the actor's space.
        const void* Space(RE::TESObjectREFR* a_ref)
        {
            static REL::Relocation<const void* (*)(RE::TESObjectREFR*)> getSpace{ fusionframework::ids::Patrol::GetSpace };
            return getSpace(a_ref);
        }

        bool CanBeUsedBy(RE::TESObjectREFR* a_point, RE::Actor* a_actor)
        {
            static REL::Relocation<bool (*)(RE::ExtraDataList*, const RE::TESObjectREFR*)> canBeUsedBy{
                fusionframework::ids::Patrol::GetPatrolRefCanBeUsedBy };
            auto* extra = a_point->extraList.get();
            return !extra || canBeUsedBy(extra, a_actor);
        }

        void SetCurrentReference(PatrolActorPackageData* a_data, std::uint32_t a_index, bool a_waitForOccupied)
        {
            static REL::Relocation<void (*)(PatrolActorPackageData*, std::uint32_t, bool)> setCurrent{
                fusionframework::ids::Patrol::SetCurrentReference };
            setCurrent(a_data, a_index, a_waitForOccupied);
        }

        void StartAtNearestPoint(PatrolActorPackageData* a_data, const RE::NiPoint3* a_actorPos, bool, bool a_waitForOccupied)
        {
            const auto actor = a_data->actor.get();
            if (!actor)
                return;
            const auto* space = Space(actor.get());
            std::vector<PatrolPoint> points(a_data->references.size());
            for (std::uint32_t i = 0; i < points.size(); ++i) {
                const auto point = a_data->references[i].get();
                if (point)
                    points[i] = { point->data.location.x, point->data.location.y,
                        Space(point.get()) == space && CanBeUsedBy(point.get(), actor.get()) };
            }
            if (const auto nearest = NearestPatrolPoint(points, a_actorPos->x, a_actorPos->y))
                SetCurrentReference(a_data, *nearest, a_waitForOccupied);
            a_data->patrolForward = true;
        }
    }

    void Install()
    {
        const auto runtime = VerifiedRuntime("patrol start at nearest");
        if (!runtime)
            return;
        const auto entry = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Patrol::StartAtNearestPoint }.address();
        if (!VerifySite("patrol start at nearest", entry, *runtime ? kEntryOg : kEntryAe))
            return;
        const fusionframework::hooks::Hook hook{ entry, reinterpret_cast<void*>(&StartAtNearestPoint), &g_original };
        if (!fusionframework::hooks::Install(hook, "patrol start at nearest"))
            return;
        spdlog::info("patrol start at nearest installed: patrols with Start At Nearest pick up at their nearest point");
    }
}
