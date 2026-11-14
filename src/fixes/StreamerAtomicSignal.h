#pragma once
#include <array>
#include <cstdint>

namespace fusionfixes::atomicsignal
{
    inline constexpr std::array<std::uint8_t, 9> kSignalOg{ 0x8B,0x03,0xFF,0xC0,0x89,0x03,0x48,0x85,0xFF };
    inline constexpr std::array<std::uint8_t, 9> kSignalAe{ 0x8B,0x07,0xFF,0xC0,0x89,0x07,0x48,0x85,0xF6 };
    inline constexpr std::array<std::uint8_t, 6> SignalPatch(bool a_og)
    {
        return { 0xF0, 0xFF, static_cast<std::uint8_t>(a_og ? 0x03 : 0x07), 0x90,0x90,0x90 };
    }
    void Install(bool a_enabled);
}
