#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace fusionfixes::limits {
    enum class Table { kFullPlugins, kLightPlugins, kArchives, kAnimationSets, kArchiveList, kCount };

    struct Row {
        Table table;
        std::uint32_t used;
        std::uint32_t limit;
        // Nothing breaks at this limit, because a fix takes care of it.
        bool harmless = false;
    };

    constexpr bool Near(const Row& a_row) { return !a_row.harmless && std::uint64_t{ a_row.used } * 10 >= std::uint64_t{ a_row.limit } * 9; }

    // True once for each table that gets near its limit. Only the animation sets change while playing.
    struct Warned {
        std::array<bool, static_cast<std::size_t>(Table::kCount)> tables{};

        bool First(const Row& a_row)
        {
            auto& warned = tables[static_cast<std::size_t>(a_row.table)];
            return Near(a_row) && !warned && (warned = true);
        }
    };

    // The archive table keeps its count behind its slots, so the place of the count tells how many slots a version of the game has.
    constexpr std::optional<std::uint32_t> ArchiveSlots(std::uint32_t a_countOffset)
    {
        switch (a_countOffset) {
        case 0x1C30: return 256;
        case 0x7030: return 1024;
        default: return std::nullopt;
        }
    }
}
