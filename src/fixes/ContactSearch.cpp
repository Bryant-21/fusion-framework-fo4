#include "fusionframework/EngineFixes.h"

#include "ContactSearch.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <array>
#include <cstring>

namespace {
    // F4SE loads plugins and sends their messages on one thread.
    std::string g_requiredBy;
}

namespace fusionframework::enginefixes {
    void RequireContactSearch(std::string_view a_mod)
    {
        g_requiredBy.append(g_requiredBy.empty() ? "" : ", ").append(a_mod);
    }
}

namespace fusionfixes::contactsearch {
    namespace {
        constexpr std::ptrdiff_t kCheck = 0xAD8;
        // mov eax, r9d; and eax, edi; cmp eax, r9d: whether the points kept last step still exist.
        constexpr std::array<std::uint8_t, 8> kStock{ 0x41, 0x8B, 0xC1, 0x23, 0xC7, 0x41, 0x3B, 0xC1 };
        // The same, and whether there are four of them; ZF is set only then.
        constexpr std::array<std::uint8_t, 19> kChecked{
            0x41, 0x8B, 0xC1, 0x23, 0xC7, 0x41, 0x3B, 0xC1,
            0x75, 0x08,                    // jne ret
            0xF3, 0x41, 0x0F, 0xB8, 0xC1,  // popcnt eax, r9d
            0x83, 0xF8, 0x04,              // cmp eax, 4
            0xC3
        };

        REL::Trampoline g_trampoline{ "FusionFixes_ContactSearch" };
    }

    const std::string& RequiredBy() { return g_requiredBy; }

    void Install()
    {
        if (REX::FModule::IsRuntimeOG()) {
            spdlog::info("contact search fix skipped: 1.10.163 does not have the bug");
            return;
        }
        const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Physics::ReduceManifold }.address() + kCheck;
        if (!VerifySite("contact search fix", site, kStock)) return;

        g_trampoline.create(32);
        auto* cave = static_cast<std::uint8_t*>(g_trampoline.allocate(kChecked.size()));
        std::memcpy(cave, kChecked.data(), kChecked.size());
        const auto toCave = static_cast<std::int32_t>(reinterpret_cast<std::uintptr_t>(cave) - (site + 5));
        std::array<std::uint8_t, kStock.size()> call{ 0xE8, 0, 0, 0, 0, 0x0F, 0x1F, 0x00 };
        std::memcpy(call.data() + 1, &toCave, sizeof(toCave));
        if (!REL::WriteSafe(site, call.data(), call.size())) {
            spdlog::error("contact search fix not installed: could not write the check");
            return;
        }
        spdlog::info("contact search fix installed{}{}", g_requiredBy.empty() ? "" : " for ", g_requiredBy);
    }
}
