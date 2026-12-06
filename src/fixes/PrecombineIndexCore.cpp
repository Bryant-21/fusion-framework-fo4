#include "PrecombineIndexCore.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <cwctype>
#include <fstream>
#include <limits>

namespace fusionfixes::precombineindex {
    namespace {
        constexpr std::array<char, 4> kMagic{ 'b', 'c', 'd', 'x' };
        constexpr std::uint32_t kInnerChildren = kInnerKeys + 1;

        std::size_t Groups(std::size_t items, std::size_t perGroup) { return (items + perGroup - 1) / perGroup; }

        // Even split, so no node is left nearly empty at the end of a level.
        std::size_t GroupSize(std::size_t items, std::size_t groups, std::size_t index)
        {
            return items / groups + (index < items % groups ? 1 : 0);
        }

        void WriteCount(std::byte* page, std::uint32_t count) { std::memcpy(page + kCountOffset, &count, sizeof(count)); }

        struct Node {
            std::byte* page;
            Row max;
        };
    }

    bool IsSidecarName(std::wstring_view filename) noexcept
    {
        constexpr std::wstring_view suffix = L" - Exterior.cdx";
        return filename.size() > suffix.size() &&
            std::ranges::equal(filename.substr(filename.size() - suffix.size()), suffix,
                [](wchar_t a, wchar_t b) { return std::towlower(a) == std::towlower(b); });
    }

    bool HasSidecar(const std::filesystem::path& dir)
    {
        std::error_code error;
        for (std::filesystem::directory_iterator it(dir, error), end; !error && it != end; it.increment(error))
            if (IsSidecarName(it->path().filename().native())) return true;
        return false;
    }

    std::vector<Row> ReadRows(const std::filesystem::path& path, std::string& error)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file) {
            error = "cannot open " + path.string();
            return {};
        }
        std::array<char, 4> magic{};
        std::uint32_t count = 0;
        file.read(magic.data(), magic.size());
        file.read(reinterpret_cast<char*>(&count), sizeof(count));
        if (!file || magic != kMagic) {
            error = path.string() + " is not a bcdx index";
            return {};
        }
        std::vector<Row> rows(count);
        file.read(reinterpret_cast<char*>(rows.data()), static_cast<std::streamsize>(rows.size() * sizeof(Row)));
        if (!file || file.peek() != std::ifstream::traits_type::eof()) {
            error = path.string() + " does not hold exactly " + std::to_string(count) + " rows";
            return {};
        }
        return rows;
    }

    void AssignPlugin(std::span<Row> rows, std::uint8_t index) noexcept
    {
        constexpr std::uint64_t kPluginMask = 0xFF00'0000'0000'0000;
        for (auto& row : rows) {
            if (row.key & kPluginMask) row.key = (row.key & ~kPluginMask) | (std::uint64_t{ index } << 56);
        }
    }

    std::vector<Row> PluginOwnRows(std::vector<Row> rows, std::uint8_t index)
    {
        std::erase_if(rows, [](const Row& row) { return PluginByte(row.key) == 0; });
        AssignPlugin(rows, index);
        if (!std::ranges::is_sorted(rows)) std::ranges::sort(rows);
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        return rows;
    }

    std::uint32_t LevelsFor(std::size_t rows) noexcept
    {
        std::uint32_t levels = 1;
        for (auto nodes = Groups(rows, kLeafRows); nodes > 1; nodes = Groups(nodes, kInnerChildren)) ++levels;
        return levels;
    }

    std::size_t EngineHeadroom(std::size_t rows, std::uint32_t height, std::uint32_t rootChildren) noexcept
    {
        // 3.05M rows are the most measured to load; 6.02M crashed partway through inserting
        // (docs/re/CDX_SHADOW_INDEX.md), so a fill-based estimate alone isn't trusted past this.
        constexpr std::size_t kCeiling = 4'000'000;
        auto headroom = rows < kCeiling ? kCeiling - rows : 0;
        // Until the tree reaches its last level the root says nothing about the limit.
        if (height == kMaxHeight && rootChildren > 0) {
            const auto freeSlots = rootChildren < kInnerChildren ? kInnerChildren - rootChildren : 0;
            headroom = std::min(headroom, freeSlots * (rows / rootChildren) * 3 / 4);
        }
        return headroom;
    }

    Tree Tree::Build(std::span<const Row> rows, std::uint32_t height, std::string& error)
    {
        Tree tree;
        if (rows.empty()) {
            error = "no rows";
            return tree;
        }
        if (rows.size() > std::numeric_limits<std::uint32_t>::max()) {
            error = "too many rows";
            return tree;
        }
        const auto levels = LevelsFor(rows.size());
        if (height > kMaxHeight || levels > height) {
            error = std::to_string(rows.size()) + " rows need " + std::to_string(levels) + " levels; the engine walks " +
                    std::to_string(std::min(height, kMaxHeight));
            return tree;
        }
        if (!std::is_sorted(rows.begin(), rows.end())) {
            error = "rows are not sorted";
            return tree;
        }

        std::size_t pages = height - levels;
        for (auto nodes = Groups(rows.size(), kLeafRows);; nodes = Groups(nodes, kInnerChildren)) {
            pages += nodes;
            if (nodes == 1) break;
        }
        tree.storage_ = std::make_unique<std::byte[]>(pages * kPageSize);
        tree.pages_ = pages;
        std::byte* next = tree.storage_.get();
        auto allocate = [&next] {
            auto* page = next;
            next += kPageSize;
            return page;
        };

        std::vector<Node> level;
        const auto leaves = Groups(rows.size(), kLeafRows);
        level.reserve(leaves);
        for (std::size_t i = 0, first = 0; i < leaves; ++i) {
            const auto size = GroupSize(rows.size(), leaves, i);
            auto* page = allocate();
            std::memcpy(page, rows.data() + first, size * sizeof(Row));
            WriteCount(page, static_cast<std::uint32_t>(size) | kLeafFlag);
            first += size;
            level.push_back({ page, rows[first - 1] });
        }
        while (level.size() > 1) {
            std::vector<Node> parents;
            const auto groups = Groups(level.size(), kInnerChildren);
            parents.reserve(groups);
            for (std::size_t i = 0, first = 0; i < groups; ++i) {
                const auto size = GroupSize(level.size(), groups, i);
                auto* page = allocate();
                for (std::size_t c = 0; c < size; ++c) {
                    const auto& child = level[first + c];
                    if (c + 1 < size) std::memcpy(page + c * sizeof(Row), &child.max, sizeof(Row));
                    std::memcpy(page + kChildrenOffset + c * sizeof(void*), &child.page, sizeof(void*));
                }
                WriteCount(page, static_cast<std::uint32_t>(size - 1));
                first += size;
                parents.push_back({ page, level[first - 1].max });
            }
            level = std::move(parents);
        }
        for (auto padding = levels; padding < height; ++padding) {
            auto* page = allocate();
            std::memcpy(page + kChildrenOffset, &level.front().page, sizeof(void*));
            WriteCount(page, 0);
            level.front().page = page;
        }

        tree.root_ = level.front().page;
        tree.height_ = height;
        tree.count_ = static_cast<std::uint32_t>(rows.size());
        return tree;
    }
}
