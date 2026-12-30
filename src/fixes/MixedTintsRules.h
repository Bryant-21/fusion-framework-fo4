#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>

namespace fusionfixes::mixedtints {
    inline constexpr std::size_t kBefore = 10;
    inline constexpr std::size_t kCall = 5;
    inline constexpr std::size_t kAfter = 6;

    enum class Compiler { kOg, kNextGen };

    // The code around TESNPC::InitItemImpl's lookup of a tint in the race. Both keep the NPC in rdi, the tint in rbx (OG) or rsi:
    //   mov tint, [rcx/rax + index*8]; mov rcx, r15 (race); movzx edx, word [tint+10h]; call; mov entry, rax; test rax, rax
    inline bool IsLookup(std::span<const std::uint8_t> a_code, Compiler a_compiler)
    {
        constexpr std::array<std::uint8_t, kBefore> beforeOg{ 0x1C, 0xD1, 0x49, 0x8B, 0xCF, 0x0F, 0xB7, 0x53, 0x10, 0xE8 };
        constexpr std::array<std::uint8_t, kBefore> beforeNew{ 0x34, 0xC8, 0x49, 0x8B, 0xCF, 0x0F, 0xB7, 0x56, 0x10, 0xE8 };
        constexpr std::array<std::uint8_t, kAfter> afterOg{ 0x48, 0x8B, 0xF0, 0x48, 0x85, 0xC0 };
        constexpr std::array<std::uint8_t, kAfter> afterNew{ 0x48, 0x8B, 0xD8, 0x48, 0x85, 0xC0 };
        const bool og = a_compiler == Compiler::kOg;
        return a_code.size() >= kBefore - 1 + kCall + kAfter &&
               std::memcmp(a_code.data(), og ? beforeOg.data() : beforeNew.data(), kBefore) == 0 &&
               std::memcmp(a_code.data() + kBefore - 1 + kCall, og ? afterOg.data() : afterNew.data(), kAfter) == 0;
    }

    // Passes the tint and the NPC, which the call itself does not have, as third and fourth argument to a_target.
    inline std::array<std::uint8_t, 18> Stub(Compiler a_compiler, std::uintptr_t a_target)
    {
        std::array<std::uint8_t, 18> code{
            0x4C, 0x8B, static_cast<std::uint8_t>(a_compiler == Compiler::kOg ? 0xC3 : 0xC6),  // mov r8, rbx / rsi
            0x4C, 0x8B, 0xCF,                                                                  // mov r9, rdi
            0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,                                                // mov rax, target
            0xFF, 0xE0,                                                                        // jmp rax
        };
        std::memcpy(code.data() + 8, &a_target, sizeof(a_target));
        return code;
    }
}
