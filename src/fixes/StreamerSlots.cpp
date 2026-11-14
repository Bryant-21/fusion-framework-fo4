#include "fusionframework/Game.h"
#include "StreamerSlots.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>
#include <memory>

namespace fusionfixes::slots
{
    namespace
    {
        struct RebuildState
        {
            std::array<Entry*, kEntries> scratch;
            std::uint32_t lookups = 0;
        };
        std::unique_ptr<RebuildState> g_state;
        using Lookup = Entry** (*)(void*, std::uint32_t, std::uint64_t);
        Lookup g_find = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_StreamerSlots" };

        Entry** ControlFind(void* a_streamer, std::uint32_t a_file, std::uint64_t a_page)
        {
            if (++g_state->lookups % 4096 == 0) {
                auto* bytes = static_cast<std::byte*>(a_streamer);
                auto** table = *reinterpret_cast<Entry***>(bytes + 504);
                auto* tombstone = *reinterpret_cast<Entry**>(bytes + 528);
                Rebuild({ table, kSlots }, tombstone, g_state->scratch, [](Entry** slot, Entry* entry) {
                    InterlockedExchangePointer(reinterpret_cast<void* volatile*>(slot), entry);
                });
            }
            return g_find(a_streamer, a_file, a_page);
        }
    }

    void Install(bool a_enabled)
    {
        if (!a_enabled)
            return;
        const auto runtime = VerifiedRuntime("streamer tombstones");
        if (!runtime)
            return;
        using namespace fusionframework::ids::StreamerSlots;
        const auto lookup = REL::Relocation<std::uintptr_t>{ FindSlot }.address();
        const auto control = REL::Relocation<std::uintptr_t>{ RunControl }.address();
        const auto site = control + (*runtime ? kLookupOgOffset : kLookupAeOffset);
        if (!VerifySite("streamer FindSlot", lookup, *runtime ? std::span<const std::uint8_t>(kFindOg) : std::span<const std::uint8_t>(kFindAe)) ||
            !VerifySite("streamer control lookup", site, *runtime ? std::span<const std::uint8_t>(kCallOg) : std::span<const std::uint8_t>(kInlineAe)))
            return;
        g_find = reinterpret_cast<Lookup>(lookup);
        g_state = std::make_unique<RebuildState>();
        g_trampoline.create(64);
        if (*runtime) {
            g_trampoline.write_call<5>(site, &ControlFind);
        } else {
            auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(48));
            const auto code = LookupStub(reinterpret_cast<std::uintptr_t>(&ControlFind), site + kInlineAe.size());
            std::memcpy(stub, code.data(), code.size());
            g_trampoline.write_jmp<5>(site, reinterpret_cast<std::uintptr_t>(stub));
        }
        spdlog::info("streamer tombstone rebuild installed on the control thread; 16384 slots retained");
    }
}
