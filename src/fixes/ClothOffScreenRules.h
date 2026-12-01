#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace fusionfixes::clothoffscreen {
    // ProcessLists::UpdateClothLOD's per-cloth loop: an actor that was not rendered recently gets no cloth world.
    // The first 5 (OG) / 9 (AE) bytes are replaced by a jump to the stub; the rest pins the near test that follows.
    // OG: test r12b, r12b (visible); je remove; test dil, dil (near); je animated
    inline constexpr std::array<std::uint8_t, 10> kLoopOg{ 0x45, 0x84, 0xE4, 0x74, 0x5E, 0x40, 0x84, 0xFF, 0x74, 0x28 };
    // AE: cmp byte [rsp+24h], 0 (visible); mov esi, edx; je remove; cmp byte [rsp+20h], 0 (near); je animated
    inline constexpr std::array<std::uint8_t, 16> kLoopAe{ 0x80, 0x7C, 0x24, 0x24, 0x00, 0x8B, 0xF2, 0x74, 0x62,
        0x80, 0x7C, 0x24, 0x20, 0x00, 0x74, 0x29 };
    inline constexpr std::size_t kReplacedOg = 5;
    inline constexpr std::size_t kReplacedAe = 9;

    // Jumps to a_remove (no cloth world, the engine's off-screen path) only when the actor is neither visible nor within
    // fClothLODDistanceSqr; otherwise resumes at a_keep, the engine's own near, sit/down/dead and budget checks.
    inline std::vector<std::uint8_t> KeepNearStub(bool a_og, std::uintptr_t a_keep, std::uintptr_t a_remove)
    {
        constexpr std::array<std::uint8_t, 3> visibleOg{ 0x45, 0x84, 0xE4 };
        constexpr std::array<std::uint8_t, 3> nearOg{ 0x40, 0x84, 0xFF };
        constexpr std::array<std::uint8_t, 2> displacedAe{ 0x8B, 0xF2 };
        std::span<const std::uint8_t> visible = visibleOg;
        std::span<const std::uint8_t> nearTest = nearOg;
        std::span<const std::uint8_t> displaced;
        if (!a_og) {
            visible = std::span{ kLoopAe }.first(5);
            nearTest = std::span{ kLoopAe }.subspan(9, 5);
            displaced = displacedAe;
        }
        std::vector<std::uint8_t> code(displaced.begin(), displaced.end());
        const auto append = [&](std::span<const std::uint8_t> a_bytes) { code.insert(code.end(), a_bytes.begin(), a_bytes.end()); };
        append(visible);
        // jnz over the near test, its jnz and the 6-byte jmp to remove, onto the jmp to keep
        code.insert(code.end(), { 0x75, static_cast<std::uint8_t>(nearTest.size() + 2 + 6) });
        append(nearTest);
        code.insert(code.end(), { 0x75, 0x06 });
        code.insert(code.end(), { 0xFF, 0x25, 0x0E, 0x00, 0x00, 0x00 });  // jmp [remove]
        code.insert(code.end(), { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });  // jmp [keep]
        const auto at = code.size();
        code.resize(at + 16);
        std::memcpy(code.data() + at, &a_keep, 8);
        std::memcpy(code.data() + at + 8, &a_remove, 8);
        return code;
    }
}
