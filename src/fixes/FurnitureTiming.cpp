#include "fusionframework/Game.h"
#include "FurnitureTiming.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"

#include <algorithm>
#include <chrono>
#include <mutex>
#include <utility>

namespace fusionfixes::furnituretiming {
    namespace {
        namespace ids = fusionframework::ids::FurnitureTiming;
        constexpr std::string_view kFeature = "furniture searches";
        using Clock = std::chrono::steady_clock;
        using Milliseconds = std::chrono::duration<double, std::milli>;
        using Scan_t = void (*)(void*, void*, void*, bool);
        using Lookup_t = void* (*)(void*, std::uint32_t, const void*);

        std::array<std::uintptr_t, 2> g_original{};

        struct Search {
            std::uint32_t lookups = 0;
            Milliseconds looking{};
        };
        thread_local Search* t_search = nullptr;

        struct Minute {
            Clock::time_point start = Clock::now();
            std::uint32_t searches = 0;
            Milliseconds total{};
            Milliseconds longest{};
            Search all;
            std::uint32_t mostLookups = 0;
        };

        // The game lets one person search per frame, so the longest search is the worst frame.
        void ScanWorld(void* a_state, void* a_actor, void* a_package, bool a_flag)
        {
            Search search;
            auto* outer = std::exchange(t_search, &search);
            const auto start = Clock::now();
            reinterpret_cast<Scan_t>(g_original[0])(a_state, a_actor, a_package, a_flag);
            const auto end = Clock::now();
            t_search = outer;

            static std::mutex lock;
            static Minute minute;
            const std::scoped_lock held{ lock };
            const Milliseconds took = end - start;
            ++minute.searches;
            minute.total += took;
            minute.longest = std::max(minute.longest, took);
            minute.all.lookups += search.lookups;
            minute.all.looking += search.looking;
            minute.mostLookups = std::max(minute.mostLookups, search.lookups);
            if (end - minute.start < std::chrono::minutes{ 1 })
                return;
            spdlog::info("{}: {} in {:.0f} s, {:.2f} ms each, longest {:.2f} ms; animation lookups in them: {}, {:.4f} ms each, at most {} in one search",
                kFeature, minute.searches, std::chrono::duration<double>(end - minute.start).count(), minute.total.count() / minute.searches,
                minute.longest.count(), minute.all.lookups, minute.all.lookups ? minute.all.looking.count() / minute.all.lookups : 0.0, minute.mostLookups);
            minute = {};
        }

        void* FindAnimationSet(void* a_sets, std::uint32_t a_race, const void* a_id)
        {
            const auto original = reinterpret_cast<Lookup_t>(g_original[1]);
            auto* search = t_search;
            if (!search)
                return original(a_sets, a_race, a_id);
            const auto start = Clock::now();
            auto* found = original(a_sets, a_race, a_id);
            search->looking += Clock::now() - start;
            ++search->lookups;
            return found;
        }

        // The order of g_original.
        using Entry = std::array<std::uint8_t, 24>;
        constexpr std::array<Entry, 2> kEntriesOg{ {
            { 0x48, 0x8B, 0xC4, 0x44, 0x88, 0x48, 0x20, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41 },
            { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x49, 0x8B, 0xF0, 0x48, 0x8D, 0x4C },
        } };
        constexpr std::array<Entry, 2> kEntriesAe{ {
            { 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48, 0x89, 0x50, 0x10, 0x55, 0x53, 0x56, 0x41, 0x55, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0x90, 0x48 },
            { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x49, 0x8B, 0xF0, 0x48, 0x8B, 0xD9, 0x45, 0x33, 0xC0 },
        } };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::ScanWorld }.address(), REL::Relocation<std::uintptr_t>{ ids::FindAnimationSet }.address() };
        const auto& entries = *og ? kEntriesOg : kEntriesAe;
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (!VerifySite(kFeature, targets[i], entries[i]))
                return;
        if (Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&ScanWorld), reinterpret_cast<std::uintptr_t>(&FindAnimationSet) }, g_original))
            spdlog::info("{}: counted, one line a minute", kFeature);
    }
}
