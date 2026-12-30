#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace fusionfixes::memorylog {
    // The game's pieces of video memory for meshes, 128 MB each. It never gives one back, also not an empty one.
    struct MeshPieces
    {
        static constexpr std::size_t kCount = 8;
        std::array<std::uint32_t, kCount> used{};
        std::array<std::uint32_t, kCount> emptied{};

        void See(std::size_t a_piece, std::uint32_t a_used)
        {
            if (used[a_piece] != 0 && a_used == 0) ++emptied[a_piece];
            used[a_piece] = a_used;
        }
    };
}
