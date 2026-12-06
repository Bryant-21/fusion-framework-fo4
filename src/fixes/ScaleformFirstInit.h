#pragma once

#include <cstdint>

namespace fusionfixes::scaleforminit
{
    constexpr bool CallsTarget(const std::uint8_t* a_bytes, std::uintptr_t a_site, std::uintptr_t a_target)
    {
        if (a_bytes[0] != 0xE8)
            return false;
        const auto displacement = static_cast<std::int32_t>(static_cast<std::uint32_t>(a_bytes[1]) |
            static_cast<std::uint32_t>(a_bytes[2]) << 8 | static_cast<std::uint32_t>(a_bytes[3]) << 16 |
            static_cast<std::uint32_t>(a_bytes[4]) << 24);
        return a_site + 5 + displacement == a_target;
    }

    void Install();
}
