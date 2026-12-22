#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace fusionfixes::prefetch
{
    constexpr bool NeedsWait(std::uint64_t a_page, std::optional<std::uint8_t> a_file)
    {
        // PageCache::PrefetchAt stores ((compile index << 24) | page number) + 1.
        // Destruction of the shared cache, and any unrecognised tag, still require a full wait.
        if (!a_file || !a_page || a_page > 0x1'0000'0000ULL)
            return true;
        return ((a_page - 1) >> 24) == *a_file;
    }

    template <class Pending, class Wait>
    void Drain(std::size_t a_count, Pending a_pending, Wait a_wait)
    {
        for (std::size_t i = 0; i < a_count; ++i)
            while (a_pending(i))
                a_wait();
    }

    inline std::array<std::span<const std::uint8_t>, 6> EntryBytes(bool a_og)
    {
        static constexpr std::uint8_t close[]{ 0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x30,0x80,0x79,0x4C,0 };
        static constexpr std::uint8_t destroyOg[]{ 0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20 };
        static constexpr std::uint8_t scalarOg[]{ 0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x8B,0xDA,0x48,0x8B,0xF9 };
        static constexpr std::uint8_t scalarAe[]{ 0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xEC,0x30 };
        static constexpr std::uint8_t cache[]{ 0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0xD9 };
        static constexpr std::uint8_t prefetch[]{ 0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57 };
        static constexpr std::uint8_t release[]{ 0x48,0x85,0xC9,0x0F,0x84,0xE5,0,0,0,0x53,0x48,0x83,0xEC,0x20 };
        return { close, a_og ? std::span<const std::uint8_t>(destroyOg) : std::span<const std::uint8_t>(close),
            a_og ? std::span<const std::uint8_t>(scalarOg) : std::span<const std::uint8_t>(scalarAe), cache, prefetch, release };
    }
    void Install(bool a_enabled);
}
