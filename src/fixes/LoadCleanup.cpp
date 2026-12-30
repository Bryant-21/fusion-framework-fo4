#include "fusionframework/Game.h"
#include "LoadCleanup.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "LoadCleanupRules.h"
#include "PatchRuntime.h"

#include <REL/Trampoline.h>

#include <chrono>

namespace fusionfixes::loadcleanup {
    namespace {
        namespace ids = fusionframework::ids::LoadCleanup;
        constexpr std::string_view kFeature = "clean-up after a load";

        REL::Trampoline g_trampoline{ "FusionFixes_LoadCleanup" };
        std::array<std::uintptr_t, 1> g_cleanUp{};
        std::uint8_t* g_limit = nullptr;

        // The game looks for leftover objects made in play in the table of all records. It asks every record for its type, which
        // means a trip to memory for each one, before it looks at the id. The id is also in the table itself.
        void LoadGameCleanUp()
        {
            const bool quick = fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "bQuickLoadCleanup", false);
            const std::uint32_t limit = quick ? kFirstCreated : 0;
            std::memcpy(g_limit, &limit, sizeof(limit));
            const auto start = std::chrono::steady_clock::now();
            reinterpret_cast<void (*)()>(g_cleanUp[0])();
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            const auto* forms = RE::TESForm::GetAllForms().first;
            spdlog::info("{}: {} records in {:.1f} ms, {}", kFeature, forms ? forms->size() : 0, took.count(),
                quick ? "only the ones made in play looked at" : "every one looked at");
        }

        using Entry = std::array<std::uint8_t, 24>;
        constexpr Entry kEntryOg{ 0x48, 0x8B, 0xC4, 0x55, 0x41, 0x54, 0x41, 0x56, 0x48, 0x8D, 0x68, 0xB8, 0x48, 0x81, 0xEC, 0x30, 0x01, 0x00, 0x00, 0x48, 0x89, 0x58, 0xE0, 0x48 };
        constexpr Entry kEntryAe{ 0x48, 0x8B, 0xC4, 0x55, 0x56, 0x41, 0x55, 0x41, 0x56, 0x48, 0x8D, 0x68, 0xA1, 0x48, 0x81, 0xEC, 0xF8, 0x00, 0x00, 0x00, 0x48, 0x89, 0x58, 0xD8 };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::LoadGameCleanUp }.address() };
        const auto site = targets[0] + (*og ? ids::kReadOffsetOg : ids::kReadOffsetAe);
        const auto read = *og ? std::span<const std::uint8_t>{ kReadOg } : kReadAe;
        if (!VerifySite(kFeature, targets[0], *og ? kEntryOg : kEntryAe) || !VerifySite(kFeature, site, read))
            return;
        const auto code = Stub(*og, site + read.size());
        g_trampoline.create(code.size());
        auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(code.size()));
        std::memcpy(stub, code.data(), code.size());
        g_limit = stub + code.size() - sizeof(std::uint32_t);
        // The timed entry comes first: without it the limit stays 0 and the stub would do what the game does.
        if (!Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&LoadGameCleanUp) }, g_cleanUp))
            return;
        std::array<std::uint8_t, kReadOg.size()> patch{ 0xE9, 0x00, 0x00, 0x00, 0x00, 0x90, 0x90, 0x90, 0x90 };
        const auto displacement = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(stub) - (site + 5));
        std::memcpy(patch.data() + 1, &displacement, sizeof(displacement));
        if (REL::WriteSafe(site, patch.data(), read.size()))
            spdlog::info("{}: watched", kFeature);
        else
            spdlog::error("{}: could not write the id check; unchanged", kFeature);
    }
}
