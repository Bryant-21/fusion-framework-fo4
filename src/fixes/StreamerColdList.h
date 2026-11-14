#pragma once
#include <array>
#include <cstdint>
#include <cstring>

namespace fusionfixes::coldlist
{
    inline constexpr std::array<std::uint8_t, 13> kScanOg{ 0x48,0x3B,0x9E,0x20,0x02,0,0,0x0F,0x85,0x62,0xFE,0xFF,0xFF };
    inline constexpr std::array<std::uint8_t, 13> kScanAe{ 0x49,0x3B,0x9E,0x20,0x02,0,0,0x0F,0x84,0xB3,0,0,0 };
    inline constexpr std::array<std::uint8_t, 9> kHeadOg{ 0x4C,0x89,0xA6,0x20,0x02,0,0,0xEB,0x1D };
    inline constexpr std::array<std::uint8_t, 9> kHeadAe{ 0x4D,0x89,0x8E,0x20,0x02,0,0,0xEB,0x1D };

    inline constexpr std::uint8_t kSkipDetachedHead = 0x28;

    inline std::array<std::uint8_t, 26> ScanStub(bool a_og, std::uintptr_t a_resume)
    {
        // A null cursor must finish even if promoting a pinned cold entry changed the head.
        std::array<std::uint8_t, 26> code{ 0x48,0x85,0xDB,0x74,0x07 };
        const auto& scan = a_og ? kScanOg : kScanAe;
        std::memcpy(code.data() + 5, scan.data(), 7);
        code[12] = 0xFF;
        code[13] = 0x25;
        std::memcpy(code.data() + 18, &a_resume, 8);
        return code;
    }
    void Install(bool a_enabled);
}
