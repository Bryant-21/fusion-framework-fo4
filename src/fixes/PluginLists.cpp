#include "fusionframework/Game.h"
#include "PluginLists.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "PluginListsRules.h"

#include <algorithm>
#include <chrono>
#include <mutex>

// Every record the game reads points to a shared list of the plugins that have it. The game finds that list by walking all of
// them from the first one, for each record again.
namespace fusionfixes::pluginlists {
    namespace {
        namespace ids = fusionframework::ids::PluginLists;
        using Clock = std::chrono::steady_clock;
        using GetOrCreateFn = const List* (*)(const File*, std::uint32_t);
        using AddFn = const List* (*)(const List*, File);

        constexpr std::string_view kFeature = "plugin lists";
        constexpr std::uint64_t kCheckEvery = 1024;

        std::array<std::uintptr_t, 2> g_original{};
        const RE::BSTArray<const List*>* g_all = nullptr;

        // Records are read by the start's reading thread, the loading threads and the main thread.
        std::mutex g_lock;
        Table g_table;
        bool g_broken = false;

        struct Totals {
            std::uint64_t searches = 0;
            std::uint64_t made = 0;
            std::uint64_t passed = 0;
            std::uint64_t checks = 0;
            Clock::duration ours{};
            Clock::duration games{};
        };
        Totals g_totals;

        template <class Search>
        const List* Answer(std::span<const File> a_files, File a_added, Search a_original)
        {
            const std::scoped_lock lock{ g_lock };
            if (g_broken)
                return a_original();
            const bool check = g_totals.searches++ % kCheckEvery == 0;
            const auto start = check ? Clock::now() : Clock::time_point{};
            const auto found = g_table.Find({ g_all->data(), g_all->size() }, a_files, a_added);
            if (!found) {
                ++g_totals.made;
                return a_original();
            }
            g_totals.passed += found->position + 1;
            if (check) {
                const auto middle = Clock::now();
                const auto* games = a_original();
                ++g_totals.checks;
                g_totals.ours += middle - start;
                g_totals.games += Clock::now() - middle;
                if (games != found->list) {
                    g_broken = true;
                    spdlog::error("{}: the table and the game disagree after {} searches; the game's own search is back", kFeature, g_totals.searches);
                    return games;
                }
            }
            return found->list;
        }

        const List* GetOrCreate(const File* a_files, std::uint32_t a_count)
        {
            return Answer({ a_files, a_count }, nullptr, [&] { return reinterpret_cast<GetOrCreateFn>(g_original[0])(a_files, a_count); });
        }

        const List* Add(const List* a_list, File a_file)
        {
            const std::span files{ a_list->files, a_list->count };
            if (!a_file || std::ranges::find(files, a_file) != files.end())
                return reinterpret_cast<AddFn>(g_original[1])(a_list, a_file);
            return Answer(files, a_file, [&] { return reinterpret_cast<AddFn>(g_original[1])(a_list, a_file); });
        }

        constexpr std::array<std::uint8_t, 24> kGetOrCreate{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18,
            0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83 };
        constexpr std::array<std::uint8_t, 24> kAddOg{ 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x44, 0x8B, 0x49, 0x08, 0x33,
            0xC0, 0x48, 0x8B, 0xF2, 0x48, 0x8B, 0xF9, 0x45, 0x85 };
        constexpr std::array<std::uint8_t, 24> kAddAe{ 0x40, 0x55, 0x56, 0x48, 0x83, 0xEC, 0x38, 0x44, 0x8B, 0x51, 0x08, 0x45, 0x33, 0xC0, 0x48,
            0x8B, 0xEA, 0x48, 0x8B, 0xF1, 0x45, 0x85, 0xD2, 0x74 };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::GetOrCreate }.address(), REL::Relocation<std::uintptr_t>{ ids::Add }.address() };
        if (!VerifySite(kFeature, targets[0], kGetOrCreate) || !VerifySite(kFeature, targets[1], *og ? kAddOg : kAddAe))
            return;
        g_all = REL::Relocation<const RE::BSTArray<const List*>*>{ ids::All }.get();
        if (Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&GetOrCreate), reinterpret_cast<std::uintptr_t>(&Add) }, g_original))
            spdlog::info("{}: found through a table", kFeature);
    }

    void LogTotals()
    {
        const std::scoped_lock lock{ g_lock };
        if (g_totals.checks == 0)
            return;
        const auto each = [](Clock::duration a_time) { return std::chrono::duration<double, std::micro>(a_time).count() / static_cast<double>(g_totals.checks); };
        const auto saved = (each(g_totals.games) - each(g_totals.ours)) * static_cast<double>(g_totals.searches) / 1e6;
        spdlog::info("{}: {} searches, {} new lists, {} in the table; the game would have looked at {} lists. {} searches timed both ways: {:.2f} us with the "
                     "table, {:.2f} us the game's way = about {:.2f} s less",
            kFeature, g_totals.searches, g_totals.made, g_table.Size(), g_totals.passed, g_totals.checks, each(g_totals.ours), each(g_totals.games), saved);
    }
}
