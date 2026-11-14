#pragma once

#include <cstdint>
#include <cstring>
#include <span>

namespace fusionfixes {
    // The byte gate every moved fix checks before writing: the exact original bytes, or nothing is patched.
    inline bool SameBytes(const std::uint8_t* a_found, std::span<const std::uint8_t> a_expected)
    {
        return std::memcmp(a_found, a_expected.data(), a_expected.size()) == 0;
    }
}
