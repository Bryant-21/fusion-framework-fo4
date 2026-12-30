#include "fusionframework/Game.h"

#include "CombatAttackLocationFix.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <initializer_list>
#include <span>

// Adapted from Addictol's Navmesh Location Crash module (GPL-3.0, Dear Modding FO4).
namespace fusionfixes::attacklocation {
    namespace {
        // The attack-location navmesh flood runs two passes. Each caches the visited-triangle array's data pointer in
        // r15 before its inner edge loop, and that loop can append to the array, which reallocates it. The next read
        // goes through the freed block, by then the boundary-edge array's: vertex floats reach
        // BSNavmesh::GetEdgeVertices as a navmesh pointer. Rewritten in place, the append reloads r15 itself.
        struct Pass
        {
            std::ptrdiff_t load;    // mov r15, <visited data>
            std::ptrdiff_t append;  // the new entry's index to its address
        };

        struct Flood
        {
            std::array<Pass, 2> passes;
            std::span<const std::uint8_t> load;
            std::span<const std::uint8_t> append;
            std::ptrdiff_t rewriteAt;  // from append
            std::span<const std::uint8_t> rewrite;
        };

        constexpr std::ptrdiff_t kInnerLoop = 0x14;  // from load
        constexpr std::array<std::uint8_t, 5> kInnerLoopBytes{ 0x43, 0x3B, 0x74, 0xF7, 0x10 };  // cmp esi, [r15+r14*8+0x10]

        constexpr std::array<std::uint8_t, 4> kLoadOG{ 0x4C, 0x8B, 0x7D, 0x80 };  // mov r15, [rbp-0x80]
        constexpr std::array<std::uint8_t, 17> kAppendOG{
            0x8B, 0xC0,              // mov eax, eax
            0x48, 0x8D, 0x0C, 0x40,  // lea rcx, [rax+rax*2]
            0x48, 0x8B, 0x45, 0x80,  // mov rax, [rbp-0x80]
            0x48, 0x8D, 0x14, 0xC8,  // lea rdx, [rax+rcx*8]
            0x48, 0x85, 0xD2         // test rdx, rdx
        };
        constexpr std::array<std::uint8_t, 8> kRewriteOG{
            0x4C, 0x8B, 0x7D, 0x80,  // mov r15, [rbp-0x80]
            0x49, 0x8D, 0x14, 0xCF   // lea rdx, [r15+rcx*8]
        };
        constexpr Flood kFloodOG{ { { { 0x1F0, 0x389 }, { 0x740, 0x92C } } }, kLoadOG, kAppendOG, 6, kRewriteOG };

        constexpr std::array<std::uint8_t, 5> kLoadNG{ 0x4C, 0x8B, 0x7C, 0x24, 0x70 };  // mov r15, [rsp+0x70]
        constexpr std::array<std::uint8_t, 27> kAppendNG{
            0x48, 0x8B, 0x4C, 0x24, 0x70,  // mov rcx, [rsp+0x70]
            0x8B, 0xC0,                    // mov eax, eax
            0x48, 0x8D, 0x14, 0x40,        // lea rdx, [rax+rax*2]
            0x8B, 0x45, 0xB8,              // mov eax, [rbp-0x48]
            0x48, 0x89, 0x3C, 0xD1,        // mov [rcx+rdx*8], rdi
            0x66, 0x89, 0x5C, 0xD1, 0x08,  // mov [rcx+rdx*8+8], bx
            0x89, 0x44, 0xD1, 0x10         // mov [rcx+rdx*8+0x10], eax
        };
        constexpr std::array<std::uint8_t, 11> kRewriteNG{
            0x4C, 0x8B, 0x7C, 0x24, 0x70,  // mov r15, [rsp+0x70]
            0x49, 0x8B, 0xCF,              // mov rcx, r15
            0x8D, 0x14, 0x40               // lea edx, [rax+rax*2]
        };
        constexpr Flood kFloodNG{ { { { 0x210, 0x407 }, { 0x7B0, 0x9A7 } } }, kLoadNG, kAppendNG, 0, kRewriteNG };

        bool Matches(std::uintptr_t a_address, std::span<const std::uint8_t> a_bytes)
        {
            return std::memcmp(reinterpret_cast<const void*>(a_address), a_bytes.data(), a_bytes.size()) == 0;
        }
    }

    void Install()
    {
        const auto base = REL::Relocation<std::uintptr_t>{ RE::ID::CombatUtilities::FindValidNavmeshLocation }.address();
        const Flood& flood = REX::FModule::IsRuntimeOG() ? kFloodOG : kFloodNG;

        const auto rewritten = [&](const Pass& a_pass) { return Matches(base + a_pass.append + flood.rewriteAt, flood.rewrite); };
        const auto stock = [&](const Pass& a_pass) {
            return Matches(base + a_pass.load, flood.load) && Matches(base + a_pass.load + kInnerLoop, kInnerLoopBytes) &&
                   Matches(base + a_pass.append, flood.append);
        };
        // Addictol patches the same bytes from 1.9 on. Its older versions do not, so its presence alone says nothing.
        if (std::ranges::all_of(flood.passes, rewritten)) {
            spdlog::info("attack location fix skipped: another mod has already patched the attack-location flood");
            return;
        }
        if (!std::ranges::all_of(flood.passes, stock)) {
            spdlog::warn("attack location fix skipped: attack-location flood bytes differ from the verified runtimes");
            return;
        }
        for (const Pass& pass : flood.passes) {
            if (!REL::WriteSafe(base + pass.append + flood.rewriteAt, flood.rewrite.data(), flood.rewrite.size())) {
                spdlog::error("attack location fix not installed: could not write the attack-location flood");
                return;
            }
        }
        spdlog::info("attack location fix installed: attack-location flood reloads its visited array after appends");
    }
}
