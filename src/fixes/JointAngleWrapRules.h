#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace fusionfixes::anglewrap {
    // The end of each loop on 1.11: cmpneqss xmm0, xmm5; movd eax, xmm0; bt eax, 0; jb loop. cmpneqss is true for a NaN,
    // so a NaN angle never leaves, and an infinite one becomes NaN on its first pass: a hard freeze.
    inline constexpr std::array<std::uint8_t, 19> kLoopEnd{ 0xF3, 0x0F, 0xC2, 0xC5, 0x04, 0x66, 0x0F, 0x7E, 0xC0,
        0x0F, 0xBA, 0xE0, 0x00, 0x0F, 0x82, 0x75, 0xFF, 0xFF, 0xFF };
    inline constexpr std::ptrdiff_t kBranchInLoopEnd = 13;
    inline constexpr std::size_t kBranchSize = 6;
    // Where the jb's rel32 lands, from the jb.
    inline constexpr std::ptrdiff_t kLoopHead = -0x85;

    // After the loop the engine takes 2pi * turns (xmm7) off the angle: mulps xmm9, xmm7; subps <angle>, xmm9.
    struct Loop {
        std::ptrdiff_t applyTurns;  // from the loop's exit
        std::array<std::uint8_t, 8> applyTurnsBytes;
        std::array<std::uint8_t, 4> zeroAngle;  // xorps <angle>, <angle>
    };
    inline constexpr std::array<Loop, 2> kLoops{ {
        { 0x14, { 0x44, 0x0F, 0x59, 0xCF, 0x45, 0x0F, 0x5C, 0xF9 }, { 0x45, 0x0F, 0x57, 0xFF } },  // xmm15
        { 0x00, { 0x44, 0x0F, 0x59, 0xCF, 0x45, 0x0F, 0x5C, 0xE1 }, { 0x45, 0x0F, 0x57, 0xE4 } },  // xmm12
    } };

    // Takes the jb's place. A finite xmm5 loops on as before; an infinite or NaN one leaves with the angle, its turns and
    // xmm5 at 0, and adds one to the 32-bit counter at a_caught.
    inline std::vector<std::uint8_t> GuardStub(std::span<const std::uint8_t, 4> a_zeroAngle, std::uintptr_t a_head,
        std::uintptr_t a_exit, std::uintptr_t a_caught)
    {
        std::vector<std::uint8_t> code{
            0x73, 0x00,                    // jnc exit
            0x66, 0x0F, 0x7E, 0xE8,        // movd eax, xmm5
            0x25, 0x00, 0x00, 0x80, 0x7F,  // and eax, 0x7F800000
            0x3D, 0x00, 0x00, 0x80, 0x7F,  // cmp eax, 0x7F800000
            0x75, 0x00,                    // jne head
            0x0F, 0x57, 0xFF,              // xorps xmm7, xmm7
            0x0F, 0x57, 0xED,              // xorps xmm5, xmm5
        };
        const auto append = [&](std::span<const std::uint8_t> a_bytes) { code.insert(code.end(), a_bytes.begin(), a_bytes.end()); };
        const auto appendAddress = [&](std::uintptr_t a_address) {
            const auto at = code.size();
            code.resize(at + sizeof(a_address));
            std::memcpy(code.data() + at, &a_address, sizeof(a_address));
        };
        append(a_zeroAngle);
        append(std::array<std::uint8_t, 2>{ 0x48, 0xB8 });  // mov rax, a_caught
        appendAddress(a_caught);
        append(std::array<std::uint8_t, 5>{ 0xF0, 0xFF, 0x00, 0xEB, 0x00 });  // lock inc dword [rax]; jmp exit
        const auto leave = code.size() - 2;
        const auto head = code.size();
        append(std::array<std::uint8_t, 6>{ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });
        appendAddress(a_head);
        const auto exit = code.size();
        append(std::array<std::uint8_t, 6>{ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });
        appendAddress(a_exit);
        code[1] = static_cast<std::uint8_t>(exit - 2);
        code[17] = static_cast<std::uint8_t>(head - 18);
        code[leave + 1] = static_cast<std::uint8_t>(exit - (leave + 2));
        return code;
    }
}
