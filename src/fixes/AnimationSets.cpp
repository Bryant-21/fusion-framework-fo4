#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "AnimationSets.h"
#include "AnimationSetsRules.h"
#include "PatchRuntime.h"

#include <algorithm>
#include <atomic>
#include <mutex>

// The game takes "the last free number" for a new animation set without looking whether one is left. The 128th set in use at
// once reads 4 GB behind the empty list and crashes. Here it shares a number instead.
namespace fusionfixes::animationsets {
    namespace {
        constexpr std::string_view kFeature = "animation sets";

        struct SetData {
            std::byte task[0x190];
            RE::BSFixedString file;  // 190
            std::uint64_t identifier;
            std::uint16_t users;     // 1A0
            std::uint8_t number;     // 1A2
        };
        static_assert(offsetof(SetData, file) == 0x190 && offsetof(SetData, users) == 0x1A0 && offsetof(SetData, number) == 0x1A2);

        struct Sets {
            void* unk00;
            RE::BSTHashMap<std::uint64_t, SetData*> map;  // 08
            std::uint8_t* free;                           // 38
            std::uint32_t capacity;                       // 40
            std::uint32_t pad44;
            std::uint32_t freeCount;                      // 48
            std::uint32_t pad4C;
            RE::BSSpinLock lock;                          // 50
        };
        static_assert(offsetof(Sets, map) == 0x08 && offsetof(Sets, free) == 0x38 && offsetof(Sets, freeCount) == 0x48 && offsetof(Sets, lock) == 0x50);

        struct HeldSet {
            std::uint64_t handle;
            std::byte unk08[0x38];
            std::uint8_t users;      // 40
            bool waitingForRemoval;  // 41
        };
        static_assert(sizeof(HeldSet) == 0x48);

        struct HeldSets {
            RE::BSTArray<HeldSet> sets;  // 00
            std::byte unk18[0x10];
            RE::BSSpinLock* lock;        // 28
        };
        static_assert(offsetof(HeldSets, lock) == 0x28);
        constexpr std::size_t kGraphHeldSets = 0x3A0;

        using RequestFn = bool (*)(void*, const std::byte*, const RE::BSFixedString*, const void*, const void*, const void*, std::uint64_t*);
        using LoadFn = bool (*)(Sets*, const RE::BSFixedString*, const void*, const void*, const void*, std::uint64_t*);
        using RemoveFn = void (*)(Sets*, const std::uint64_t*);
        RequestFn g_request = nullptr;
        LoadFn g_load = nullptr;
        RemoveFn g_remove = nullptr;

        // The game's own code runs alone while more numbers are free than threads could take at once.
        constexpr std::uint32_t kPlenty = 16;
        std::recursive_mutex g_scarce;
        std::atomic_bool g_shared = false;
        bool g_installed = false;
        // The animation graph whose request runs on this thread.
        thread_local const std::byte* g_graph = nullptr;

        std::vector<std::uint64_t> HeldByRequester()
        {
            std::vector<std::uint64_t> handles;
            auto* held = g_graph ? *reinterpret_cast<HeldSets* const*>(g_graph + kGraphHeldSets) : nullptr;
            if (!held || !held->lock)
                return handles;
            const RE::BSAutoLock lock{ *held->lock };
            for (const auto& set : held->sets)
                if (set.users || set.waitingForRemoval)
                    handles.push_back(set.handle);
            return handles;
        }

        // Under the lock of a_sets.
        void ShareNumber(Sets& a_sets, const RE::BSFixedString& a_file, std::span<const std::uint64_t> a_held)
        {
            std::vector<Set> sets;
            for (const auto& [handle, data] : a_sets.map)
                if (data)
                    sets.push_back({ data->number, data->users, data->file == a_file, std::ranges::contains(a_held, handle) });
            const auto number = NumberToShare(sets);
            if (!number || !a_sets.capacity)
                return;
            a_sets.free[a_sets.freeCount++] = number;
            if (!g_shared.exchange(true))
                spdlog::warn("{}: all {} numbers are in use, new sets share one from now on", kFeature, kNumbers - 1);
        }

        void DropTakenNumbers(Sets& a_sets)
        {
            const RE::BSAutoLock lock{ a_sets.lock };
            Taken taken;
            for (const auto& [handle, data] : a_sets.map)
                if (data && data->number < kNumbers)
                    taken.set(data->number);
            a_sets.freeCount = static_cast<std::uint32_t>(KeepFree({ a_sets.free, a_sets.freeCount }, taken));
        }

        bool Request(void* a_this, const std::byte* a_graph, const RE::BSFixedString* a_file, const void* a_folders, const void* a_files,
            const void* a_priority, std::uint64_t* a_handle)
        {
            const auto* outer = std::exchange(g_graph, a_graph);
            const bool result = g_request(a_this, a_graph, a_file, a_folders, a_files, a_priority, a_handle);
            g_graph = outer;
            return result;
        }

        bool Load(Sets* a_sets, const RE::BSFixedString* a_file, const void* a_folders, const void* a_files, const void* a_priority, std::uint64_t* a_handle)
        {
            if (std::atomic_ref{ a_sets->freeCount }.load() > kPlenty)
                return g_load(a_sets, a_file, a_folders, a_files, a_priority, a_handle);

            // Only this function takes numbers, so the one added below is still there when the game asks for it.
            const std::scoped_lock alone{ g_scarce };
            const auto held = HeldByRequester();
            bool added = false;
            {
                const RE::BSAutoLock lock{ a_sets->lock };
                if (!a_sets->freeCount) {
                    ShareNumber(*a_sets, *a_file, held);
                    added = true;
                }
            }
            const bool result = g_load(a_sets, a_file, a_folders, a_files, a_priority, a_handle);
            // The set may have been loaded already, and then the added number is left over.
            if (added)
                DropTakenNumbers(*a_sets);
            return result;
        }

        void Remove(Sets* a_sets, const std::uint64_t* a_handle)
        {
            g_remove(a_sets, a_handle);
            // The game gives the number back with the first of its sets that goes.
            if (g_shared)
                DropTakenNumbers(*a_sets);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        // Request reads the graph's sets at +3A0h, Remove on 1.10.163 the lock at +50h.
        constexpr std::array<std::uint8_t, 20> requestOg{ 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x56, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B, 0xB2, 0xA0, 0x03, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 21> requestNew{ 0x48, 0x89, 0x54, 0x24, 0x10, 0x55, 0x41, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x60, 0x4C, 0x8B, 0xB2, 0xA0, 0x03, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 21> loadOg{ 0x4C, 0x89, 0x4C, 0x24, 0x20, 0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x60 };
        constexpr std::array<std::uint8_t, 22> loadNew{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x4C, 0x89, 0x4C, 0x24, 0x20, 0x55, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x50 };
        constexpr std::array<std::uint8_t, 17> removeOg{ 0x40, 0x53, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x38, 0x48, 0x89, 0x74, 0x24, 0x30, 0x48, 0x8D, 0x59, 0x50 };
        constexpr std::array<std::uint8_t, 16> removeNew{ 0x40, 0x57, 0x41, 0x55, 0x48, 0x83, 0xEC, 0x58, 0x48, 0x89, 0x5C, 0x24, 0x78, 0x48, 0x8B, 0xF9 };
        using Bytes = std::span<const std::uint8_t>;

        namespace ids = fusionframework::ids::AnimationSets;
        const std::array<std::uintptr_t, 3> sites{ REL::Relocation<std::uintptr_t>{ ids::Request }.address(), REL::Relocation<std::uintptr_t>{ ids::Load }.address(),
            REL::Relocation<std::uintptr_t>{ ids::Remove }.address() };
        if (!VerifySite(kFeature, sites[0], *og ? Bytes{ requestOg } : Bytes{ requestNew }) ||
            !VerifySite(kFeature, sites[1], *og ? Bytes{ loadOg } : Bytes{ loadNew }) ||
            !VerifySite(kFeature, sites[2], *og ? Bytes{ removeOg } : Bytes{ removeNew }))
            return;
        using fusionframework::hooks::Hook;
        const std::array hooks{ Hook{ sites[0], reinterpret_cast<void*>(&Request), reinterpret_cast<void**>(&g_request) },
            Hook{ sites[1], reinterpret_cast<void*>(&Load), reinterpret_cast<void**>(&g_load) },
            Hook{ sites[2], reinterpret_cast<void*>(&Remove), reinterpret_cast<void**>(&g_remove) } };
        g_installed = fusionframework::hooks::Install(hooks, kFeature);
        if (g_installed)
            spdlog::info("{} installed: sets share a number when all are in use", kFeature);
    }

    std::optional<Use> InUse()
    {
        static const bool verified = VerifiedRuntime(kFeature).has_value();
        auto* sets = verified ? *REL::Relocation<Sets**>{ fusionframework::ids::AnimationSets::Singleton } : nullptr;
        if (!sets)
            return std::nullopt;
        const RE::BSAutoLock lock{ sets->lock };
        return Use{ static_cast<std::uint32_t>(sets->map.size()), g_installed };
    }
}
