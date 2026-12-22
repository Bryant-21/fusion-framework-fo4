#include "fusionframework/Game.h"
#include "BSFilePrefetch.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::prefetch
{
    namespace
    {
        struct ReadState
        {
            std::uint64_t bytes;
            std::uint64_t page;
            long requested;
            long completed;
        };
        static_assert(sizeof(ReadState) == 24);
        std::array<std::uintptr_t, 6> g_original{};

        void* Cache(void* a_file)
        {
            return *reinterpret_cast<void**>(static_cast<std::byte*>(a_file) + 408);
        }

        void WaitCache(void* a_cache, std::optional<std::uint8_t> a_file = std::nullopt)
        {
            if (!a_cache)
                return;
            auto* bytes = static_cast<std::byte*>(a_cache);
            auto* lock = reinterpret_cast<CRITICAL_SECTION*>(bytes + 64);
            EnterCriticalSection(lock);
            const auto event = *reinterpret_cast<HANDLE*>(bytes + 104);
            const auto count = *reinterpret_cast<std::uint32_t*>(bytes + 112);
            auto* reads = *reinterpret_cast<ReadState**>(bytes + 200);
            Drain(count, [reads, a_file](std::size_t i) {
                if (!NeedsWait(reads[i].page, a_file))
                    return false;
                return _InterlockedCompareExchange(&reads[i].requested, 0, 0) !=
                    _InterlockedCompareExchange(&reads[i].completed, 0, 0);
            }, [event] {
                // The event is auto-reset and shared; another waiter may consume a completion wake.
                WaitForSingleObjectEx(event, 50, FALSE);
            });
            LeaveCriticalSection(lock);
        }

        void WaitFile(void* a_file)
        {
            if (auto* cache = Cache(a_file))
                WaitCache(cache, *(static_cast<std::uint8_t*>(a_file) + 424));
        }

        void CloseHook(void* a_file)
        {
            WaitFile(a_file);
            reinterpret_cast<void (*)(void*)>(g_original[0])(a_file);
        }
        void* DestroyHook(void* a_file)
        {
            WaitFile(a_file);
            return reinterpret_cast<void* (*)(void*)>(g_original[1])(a_file);
        }
        void* ScalarHook(void* a_file, std::uint32_t a_flags)
        {
            WaitFile(a_file);
            return reinterpret_cast<void* (*)(void*, std::uint32_t)>(g_original[2])(a_file, a_flags);
        }
        void* CacheDestroyHook(void* a_cache)
        {
            WaitCache(a_cache);
            return reinterpret_cast<void* (*)(void*)>(g_original[3])(a_cache);
        }
        bool PrefetchHook(void* a_file, std::uint64_t a_size, std::uint64_t a_offset, std::uint32_t a_priority)
        {
            return Cache(a_file) && reinterpret_cast<bool (*)(void*, std::uint64_t, std::uint64_t, std::uint32_t)>(
                g_original[4])(a_file, a_size, a_offset, a_priority);
        }
        void ReleaseHook(void* a_cache)
        {
            WaitCache(a_cache);
            reinterpret_cast<void (*)(void*)>(g_original[5])(a_cache);
        }
    }

    void Install(bool a_enabled)
    {
        if (!a_enabled)
            return;
        const auto runtime = VerifiedRuntime("BSFile prefetch lifetime");
        if (!runtime)
            return;
        using namespace fusionframework::ids::BSFilePrefetch;
        const std::array targets{
            REL::Relocation<std::uintptr_t>{ Close }.address(),
            REL::Relocation<std::uintptr_t>{ RE::ID::BSFile::Dtor }.address(),
            REL::Relocation<std::uintptr_t>{ ScalarDestroy }.address(),
            REL::Relocation<std::uintptr_t>{ RE::ID::BSFile_PageCache::Dtor }.address(),
            REL::Relocation<std::uintptr_t>{ Prefetch }.address(),
            *runtime ? std::uintptr_t{ 0 } : REL::Relocation<std::uintptr_t>{ CacheReleaseAe }.address() };
        const std::array hooks{ reinterpret_cast<std::uintptr_t>(&CloseHook), reinterpret_cast<std::uintptr_t>(&DestroyHook),
            reinterpret_cast<std::uintptr_t>(&ScalarHook), reinterpret_cast<std::uintptr_t>(&CacheDestroyHook),
            reinterpret_cast<std::uintptr_t>(&PrefetchHook), reinterpret_cast<std::uintptr_t>(&ReleaseHook) };
        const auto bytes = EntryBytes(*runtime);
        const std::size_t count = *runtime ? 5 : 6;
        for (std::size_t i = 0; i < count; ++i)
            if (!VerifySite("BSFile prefetch lifetime", targets[i], bytes[i]))
                return;
        auto at = targets;
        // The release entry starts with a je rel32 the detour relocates into a broken trampoline (AE crash).
        at[5] += *runtime ? 0 : kCacheReleaseBodyAeOffset;
        if (!Detour("BSFile prefetch lifetime", at, hooks, g_original, count))
            return;
        spdlog::info("BSFile prefetch lifetime waits installed; uncached prefetch disabled");
    }
}
