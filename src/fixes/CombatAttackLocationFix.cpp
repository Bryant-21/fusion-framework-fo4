#include "fusionframework/Game.h"

#include "CombatAttackLocationFix.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <array>
#include <span>
#include <cstring>

namespace fusionfixes::attacklocation {
    namespace {
        // The attack-location navmesh flood caches the visited-triangle array's data
        // pointer in r15 once per outer pass. Its inner edge loop can append to that
        // array, which reallocates it, then branches back to a read through the stale
        // r15. The freed block is reused by the boundary-edge array, so the engine
        // passes vertex floats to BSNavmesh::GetEdgeVertices as a navmesh pointer.
        constexpr std::ptrdiff_t kInnerBackEdge = 0xA69;
        constexpr std::array<std::uint8_t, 11> kInnerBackEdgeBytes{
            0xFF, 0xC6,                         // inc esi
            0x83, 0xFE, 0x03,                   // cmp esi, 3
            0x0F, 0x8C, 0x50, 0xFD, 0xFF, 0xFF  // jl loop
        };
        constexpr std::ptrdiff_t kJlDisplacement = kInnerBackEdge + 7;

        constexpr std::ptrdiff_t kOuterLoad = 0x7B0;
        constexpr std::array<std::uint8_t, 5> kReloadVisitedData{ 0x4C, 0x8B, 0x7C, 0x24, 0x70 };  // mov r15, [rsp+0x70]

        constexpr std::ptrdiff_t kInnerLoop = 0x7C4;
        constexpr std::array<std::uint8_t, 5> kInnerLoopBytes{ 0x43, 0x3B, 0x74, 0xF7, 0x10 };  // cmp esi, [r15+r14*8+0x10]

        REL::Trampoline g_trampoline{ "FusionFixes_CombatAttackLocation" };

        bool Matches(std::uintptr_t a_address, std::span<const std::uint8_t> a_bytes)
        {
            return std::memcmp(reinterpret_cast<const void*>(a_address), a_bytes.data(), a_bytes.size()) == 0;
        }
    }

    void Install()
    {
        // Addictol's Navmesh Location Crash module patches the same flood, on both of its passes and OG too.
        // shortcut: skips even when Addictol's module is turned off in its TOML; read bNavmeshLocationCrash if that matters.
        if (::GetModuleHandleW(L"Addictol.dll")) {
            spdlog::info("attack location fix skipped: Addictol is loaded and fixes this flood itself");
            return;
        }
        if (REX::FModule::IsRuntimeOG()) {
            spdlog::info("attack location fix skipped: the patched routine is verified for next-gen runtimes only");
            return;
        }
        REL::Relocation<std::uintptr_t> flood{ RE::ID::CombatUtilities::FindValidNavmeshLocation };
        const auto base = flood.address();
        if (!Matches(base + kInnerBackEdge, kInnerBackEdgeBytes) ||
            !Matches(base + kOuterLoad, kReloadVisitedData) ||
            !Matches(base + kInnerLoop, kInnerLoopBytes)) {
            spdlog::warn("attack location fix skipped: attack-location flood bytes differ from the verified runtime");
            return;
        }

        g_trampoline.create(16);
        auto* cave = static_cast<std::uint8_t*>(g_trampoline.allocate(kReloadVisitedData.size() + 5));
        std::memcpy(cave, kReloadVisitedData.data(), kReloadVisitedData.size());
        const auto jmp = reinterpret_cast<std::uintptr_t>(cave) + kReloadVisitedData.size();
        const auto toLoop = static_cast<std::int32_t>(base + kInnerLoop - (jmp + 5));
        cave[kReloadVisitedData.size()] = 0xE9;
        std::memcpy(cave + kReloadVisitedData.size() + 1, &toLoop, sizeof(toLoop));

        const auto toCave = static_cast<std::int32_t>(
            reinterpret_cast<std::uintptr_t>(cave) - (base + kJlDisplacement + sizeof(std::int32_t)));
        if (!REL::WriteSafeData(base + kJlDisplacement, toCave)) {
            spdlog::error("attack location fix not installed: could not write the inner loop branch");
            return;
        }
        spdlog::info("attack location fix installed: attack-location flood reloads its visited array after appends");
    }
}
