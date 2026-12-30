#include "fusionframework/Game.h"

#include "MissingPathData.h"
#include "PatchRuntime.h"
#include "PathAndPowerRules.h"
#include "../GameIDs.h"

#include <RE/B/BSPathingLocation.h>
#include <RE/B/BSPathingRequest.h>
#include <RE/N/NavMesh.h>

#include <atomic>

namespace fusionfixes::missingpathdata {
    namespace {
        namespace ids = fusionframework::ids::MissingPathData;
        using namespace fusionfixes::pathandpower;

        // BSScrapArray<NiPointer<NavMesh>>, filled by the engine.
        struct NavMeshList {
            void* heap;
            RE::NavMesh** meshes;
            std::uint32_t capacity;
            std::uint32_t pad14;
            std::uint32_t count;
        };
        static_assert(offsetof(NavMeshList, count) == 0x18);
        static_assert(offsetof(RE::BSPathingRequest, optionalStartArray) == 0x120);
        static_assert(offsetof(RE::BSNavmesh, navmeshInfo) == 0x1E8);

        using Write_t = void (*)(RE::BSPathingRequest*, RE::BSPathingStreamWrite*);
        using FindPoint_t = bool (*)(void*, RE::BSPathingLocation*, RE::BSPathingLocation*, RE::BSPathingLocation*);
        using NavMeshes_t = bool (*)(void*, NavMeshList*);
        Write_t g_write = nullptr;
        FindPoint_t g_findEntry = nullptr;
        FindPoint_t g_findExit = nullptr;
        NavMeshes_t g_navMeshes = nullptr;
        std::atomic_bool g_startsReported = false;
        Reported g_places;
        Reported g_meshes;

        // The cause is not known, so the line stays in the log for whoever finds it.
        void Write(RE::BSPathingRequest* a_request, RE::BSPathingStreamWrite* a_stream)
        {
            struct StartList {
                const void* data;
                std::uint64_t capacity;
                std::uint32_t count;
            };
            auto& starts = reinterpret_cast<StartList&>(a_request->optionalStartArray);
            if (ListIsMissing(starts.count, starts.data)) {
                if (!g_startsReported.exchange(true))
                    spdlog::warn("save: a path request counts {} extra start points but has no list of them; saved with none", starts.count);
                starts.count = 0;
            }
            g_write(a_request, a_stream);
        }

        bool Known(RE::BSPathingLocation& a_place)
        {
            static REL::Relocation<const RE::BSNavmeshInfo* (*)(const RE::BSPathingLocation*)> best{ ids::GetBestNavMeshInfo };
            static REL::Relocation<bool (*)(RE::BSPathingLocation*)> resolve{ ids::ResolveNavMeshInfoOnly };
            const bool known = pathandpower::Known(
                a_place, [](const auto& a_at) { return best(&a_at) != nullptr; }, [](auto& a_at) { resolve(&a_at); });
            if (!known) {
                const auto& at = a_place.location;
                const auto square = [](float a_value) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(a_value / 4096.0F)) & 0xFFFF; };
                if (g_places.First(square(at.x) << 16 | square(at.y)))
                    spdlog::warn("path: no navmesh is known at {:.0f}, {:.0f}, {:.0f}; an actor's way through there is given up", at.x, at.y, at.z);
            }
            return known;
        }

        // The game answers false itself when it finds no way in or out.
        bool HasPathData(RE::BSPathingLocation& a_place, RE::BSPathingLocation& a_neighbour)
        {
            return Known(a_place) && (!NeedsNeighbour(a_place.clientData) || Known(a_neighbour));
        }

        bool FindEntry(void* a_builder, RE::BSPathingLocation* a_previous, RE::BSPathingLocation* a_current, RE::BSPathingLocation* a_entry)
        {
            return HasPathData(*a_current, *a_previous) && g_findEntry(a_builder, a_previous, a_current, a_entry);
        }

        bool FindExit(void* a_builder, RE::BSPathingLocation* a_current, RE::BSPathingLocation* a_next, RE::BSPathingLocation* a_exit)
        {
            return HasPathData(*a_current, *a_next) && g_findExit(a_builder, a_current, a_next, a_exit);
        }

        // Every caller hands each navmesh's info on untested, and the lists kept on an obstacle are filled from here.
        bool NavMeshes(void* a_obstacle, NavMeshList* a_list)
        {
            const bool result = g_navMeshes(a_obstacle, a_list);
            a_list->count = Filter(a_list->meshes, a_list->count,
                [](const RE::NavMesh* a_mesh) { return a_mesh->navmeshInfo != nullptr; },
                [](RE::NavMesh* a_mesh) {
                    if (g_meshes.First(a_mesh->GetFormID()))
                        spdlog::warn("obstacle: navmesh {:08X} has no navmesh info; doors and obstacles on it are left out", a_mesh->GetFormID());
                    if (a_mesh->DecRef() == 0)
                        delete a_mesh;
                });
            return result;
        }

        constexpr std::array<std::uint8_t, 15> kWrite{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x48, 0x83, 0xEC, 0x20 };
        constexpr std::array<std::uint8_t, 13> kEntryOg{ 0x4C, 0x89, 0x4C, 0x24, 0x20, 0x55, 0x53, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57 };
        constexpr std::array<std::uint8_t, 15> kEntryAe{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x08, 0x48, 0x89, 0x70, 0x10, 0x4C, 0x89, 0x48, 0x20 };
        constexpr std::array<std::uint8_t, 13> kExitOg{ 0x48, 0x89, 0x5C, 0x24, 0x20, 0x55, 0x56, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56 };
        constexpr std::array<std::uint8_t, 15> kExitAe{ 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x48, 0x20, 0x48, 0x89, 0x48, 0x08, 0x55, 0x53, 0x56, 0x57 };
        constexpr std::array<std::uint8_t, 17> kMeshesOg{ 0x48, 0x8B, 0xC4, 0x55, 0x41, 0x55, 0x48, 0x8D, 0x68, 0xA1, 0x48, 0x81, 0xEC, 0xB8, 0x00, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 14> kMeshesAe{ 0x48, 0x8B, 0xC4, 0x48, 0x81, 0xEC, 0xB8, 0x00, 0x00, 0x00, 0x48, 0x89, 0x68, 0x10 };

        template <class Function>
        void Guard(std::string_view a_name, const REL::VariantID& a_id, std::span<const std::uint8_t> a_bytes, Function a_hook, Function& a_original)
        {
            const auto address = REL::Relocation<std::uintptr_t>{ a_id }.address();
            if (VerifySite(a_name, address, a_bytes) &&
                fusionframework::hooks::Install(
                    fusionframework::hooks::Hook{ address, reinterpret_cast<void*>(a_hook), reinterpret_cast<void**>(&a_original) }, a_name))
                spdlog::info("{} installed", a_name);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("missing path data");
        if (!og)
            return;
        using Bytes = std::span<const std::uint8_t>;
        Guard("save of a path request without its list", ids::PathingRequestWrite, kWrite, &Write, g_write);
        Guard("path entry without navmesh info", ids::FindEntryPoint, *og ? Bytes{ kEntryOg } : Bytes{ kEntryAe }, &FindEntry, g_findEntry);
        Guard("path exit without navmesh info", ids::FindExitPoint, *og ? Bytes{ kExitOg } : Bytes{ kExitAe }, &FindExit, g_findExit);
        Guard("obstacles without navmesh info", ids::GetNavMeshListForObstacle, *og ? Bytes{ kMeshesOg } : Bytes{ kMeshesAe }, &NavMeshes, g_navMeshes);
    }
}
