#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace fusionfixes::pluginpages {
    inline constexpr std::uint32_t kStock = 5000;
    // An outdoor cell search with about 1,000 plugins reads close to 600 pages. A cache that holds fewer reads them all again
    // for every cell, so this stays well above.
    inline constexpr std::uint32_t kPages = 2048;
    inline constexpr std::size_t kPageBytes = 0x10000;

    constexpr std::uint32_t PagesFor(std::uint32_t a_setting) { return a_setting == kStock ? kPages : a_setting; }

    // The engine's record of the last read into a page, zero until the page is first used.
    struct ReadState
    {
        std::uint64_t bytes;
        std::uint64_t page;
        std::uint32_t completed;
        std::uint32_t requested;
    };
    static_assert(sizeof(ReadState) == 0x18);

    inline std::size_t Filled(std::span<const ReadState> a_pages)
    {
        return static_cast<std::size_t>(std::ranges::count_if(a_pages, [](const ReadState& a_page) { return a_page.bytes != 0; }));
    }

    constexpr double Megabytes(std::size_t a_pages) { return static_cast<double>(a_pages * kPageBytes) / (1 << 20); }
}
