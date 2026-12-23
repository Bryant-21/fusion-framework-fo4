#pragma once

#include <cstdint>
#include <cstring>

namespace fusionfixes::streaming {
inline std::int32_t Displacement(const std::uint8_t* bytes)
{
    std::int32_t value;
    std::memcpy(&value, bytes, sizeof(value));
    return value;
}

inline bool IsPresentWait(const std::uint8_t* op, std::uintptr_t site, std::uintptr_t sleepImport, std::uintptr_t presenting)
{
    // Only replace a Sleep import call whose loop immediately rechecks the renderer's Present flag.
    return op[0] == 0xFF && op[1] == 0x15 && site + 6 + Displacement(op + 2) == sleepImport &&
           op[6] == 0x8B && op[7] == 0x05 && site + 12 + Displacement(op + 8) == presenting &&
           op[12] == 0x85 && op[13] == 0xC0 && op[14] == 0x75 && (op[15] == 0xEB || op[15] == 0xED);
}
}
