#include "fusionframework/Game.h"
#include "PipboySort.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "PipboySortRules.h"

#include <chrono>
#include <utility>

namespace fusionfixes::pipboysort {
    namespace {
        namespace ids = fusionframework::ids::PipboySort;
        constexpr std::string_view kFeature = "Pip-Boy sort";
        constexpr int kLoggedSorts = 40;

        using Items = RE::BSTArray<RE::PipboyObject*>;
        using SortItems_t = void (*)(RE::PipboyInventoryData*, std::int32_t);
        using Sort_t = void (*)(Items&, const void*, std::uint32_t, std::uint32_t);
        using Partition_t = std::uint32_t (*)(Items&, const void*, std::uint32_t, std::uint32_t);
        static_assert(offsetof(RE::PipboyInventoryData, sortedItems) == 0x150);

        // 1.10.163 has the first partition in the caller and the recursion on its own; later versions have only the recursion.
        std::array<std::uintptr_t, 3> g_original{};
        // The thread that turns the Pip-Boy's pages sorts, one list at a time.
        bool g_quick = false;
        int g_toLog = kLoggedSorts;

        // The game takes the first entry as the dividing one, which is the slowest choice for a list that is already in order,
        // and it nearly always is: the list stays sorted while items come and go, and every page turn sorts it again.
        void SortRange(Items& a_items, const void* a_sorter, std::uint32_t a_first, std::uint32_t a_last)
        {
            static const REL::Relocation<int (*)(const void*, RE::PipboyObject*, RE::PipboyObject*)> compare{ ids::Compare };
            if (a_first < a_last)
                Sort(std::span{ a_items.data() + a_first, a_last - a_first + 1 },
                    [&](RE::PipboyObject* a_left, RE::PipboyObject* a_right) { return compare(a_sorter, a_left, a_right); });
        }

        void QuickSort(Items& a_items, const void* a_sorter, std::uint32_t a_first, std::uint32_t a_last)
        {
            if (g_quick)
                SortRange(a_items, a_sorter, a_first, a_last);
            else
                reinterpret_cast<Sort_t>(g_original[1])(a_items, a_sorter, a_first, a_last);
        }

        // The last place as the dividing one leaves the caller a list in order and nothing behind it.
        std::uint32_t Partition(Items& a_items, const void* a_sorter, std::uint32_t a_first, std::uint32_t a_last)
        {
            if (!g_quick)
                return reinterpret_cast<Partition_t>(g_original[2])(a_items, a_sorter, a_first, a_last);
            SortRange(a_items, a_sorter, a_first, a_last);
            return a_last;
        }

        void SortItems(RE::PipboyInventoryData* a_inventory, std::int32_t a_field)
        {
            const bool quick = fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "bQuickPipboySort", false);
            if (std::exchange(g_quick, quick) != quick)
                g_toLog = kLoggedSorts;
            const auto start = std::chrono::steady_clock::now();
            reinterpret_cast<SortItems_t>(g_original[0])(a_inventory, a_field);
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            if (g_toLog > 0) {
                --g_toLog;
                spdlog::info("{} ({}): {} entries in {:.2f} ms", kFeature, quick ? "quick" : "the game's", a_inventory->sortedItems.size(), took.count());
            }
        }

        // The order of g_original.
        using Entry = std::array<std::uint8_t, 18>;
        constexpr std::array<Entry, 3> kEntriesOg{ {
            { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x20 },
            { 0x45, 0x3B, 0xC1, 0x73, 0x7F, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x48, 0x89, 0x54 },
            { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C },
        } };
        constexpr std::array<Entry, 2> kEntriesAe{ {
            { 0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x89, 0x5C, 0x24, 0x50, 0x48, 0x89, 0x6C, 0x24, 0x60, 0x8B, 0xEA },
            { 0x45, 0x3B, 0xC1, 0x0F, 0x83, 0xF3, 0x00, 0x00, 0x00, 0x44, 0x89, 0x4C, 0x24, 0x20, 0x55, 0x41, 0x55, 0x41 },
        } };
        constexpr Entry kCompareOg{ 0x40, 0x53, 0x55, 0x56, 0x41, 0x54, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x60, 0x33, 0xDB, 0x49, 0x8B, 0xF0, 0x48 };
        constexpr Entry kCompareAe{ 0x40, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x48, 0x33, 0xFF, 0x49, 0x8B };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto entries = *og ? std::span<const Entry>{ kEntriesOg } : kEntriesAe;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::SortItems }.address(), REL::Relocation<std::uintptr_t>{ ids::Sort }.address(),
            *og ? REL::Relocation<std::uintptr_t>{ ids::PartitionOg }.address() : 0 };
        for (std::size_t i = 0; i < entries.size(); ++i)
            if (!VerifySite(kFeature, targets[i], entries[i]))
                return;
        if (!VerifySite(kFeature, REL::Relocation<std::uintptr_t>{ ids::Compare }.address(), *og ? kCompareOg : kCompareAe))
            return;
        if (Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&SortItems), reinterpret_cast<std::uintptr_t>(&QuickSort),
                reinterpret_cast<std::uintptr_t>(&Partition) }, g_original, entries.size()))
            spdlog::info("{}: watched", kFeature);
    }
}
