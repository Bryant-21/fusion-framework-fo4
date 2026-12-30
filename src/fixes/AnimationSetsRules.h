#pragma once

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <span>
#include <tuple>

namespace fusionfixes::animationsets {
    // An animation set is a behavior file with a list of animation folders. Each set in use has a number, 1 to 127, that
    // goes into the ids of its state machines.
    inline constexpr std::size_t kNumbers = 128;
    inline constexpr std::uint32_t kMostSets = kNumbers - 1;
    using Taken = std::bitset<kNumbers>;

    struct Set {
        std::uint8_t number;
        std::uint16_t users;
        // The behavior file of the new set.
        bool sameFile;
        // The actor that asks for the new set holds this one.
        bool sameActor;
    };

    // The number a new set shares while none is free; 0 without any set. Ids only have to differ inside one actor. An actor
    // keeps sets of different files side by side (body, weapon) but two of one file only while it changes from one to the other.
    inline std::uint8_t NumberToShare(std::span<const Set> a_sets)
    {
        struct Use {
            std::uint32_t users{};
            bool otherFile{};
            bool sameActor{};
        };
        std::array<Use, kNumbers> uses{};
        Taken taken;
        for (const auto& set : a_sets) {
            if (set.number == 0 || set.number >= kNumbers)
                continue;
            taken.set(set.number);
            auto& use = uses[set.number];
            use.users += set.users;
            use.otherFile |= !set.sameFile;
            use.sameActor |= set.sameActor;
        }
        const auto cost = [&](std::size_t n) { return std::tuple{ uses[n].sameActor, uses[n].otherFile, uses[n].users }; };
        std::size_t best = 0;
        for (std::size_t n = 1; n < kNumbers; ++n)
            if (taken[n] && (!best || cost(n) < cost(best)))
                best = n;
        return static_cast<std::uint8_t>(best);
    }

    // Leaves each number that no set uses in the free list once and drops the others. Returns the new length.
    inline std::size_t KeepFree(std::span<std::uint8_t> a_free, Taken a_taken)
    {
        std::size_t kept = 0;
        for (const auto number : a_free) {
            if (number >= kNumbers || a_taken[number])
                continue;
            a_taken.set(number);
            a_free[kept++] = number;
        }
        return kept;
    }
}
