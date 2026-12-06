#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Engine-free half of the exterior precombine index: reads a `.cdx` and builds a B+tree in the
// engine's own node layout (docs/re/CDX_SHADOW_INDEX.md). PrecombineIndex.cpp installs the tree
// and routes queries to it.
namespace fusionfixes::precombineindex {
    inline constexpr std::size_t kPageSize = 0x1000;
    inline constexpr std::uint32_t kLeafRows = 254;
    inline constexpr std::uint32_t kInnerKeys = 170;
    inline constexpr std::size_t kChildrenOffset = 0xAA0;
    inline constexpr std::size_t kCountOffset = 0xFFC;
    inline constexpr std::uint32_t kLeafFlag = 0x8000'0000;
    // The engine's cursor holds three levels.
    inline constexpr std::uint32_t kMaxHeight = 3;

    // Laid out and ordered as the engine compares rows: (kind | cell << 32), then
    // (value | extra << 32), both unsigned.
    struct Row {
        std::uint64_t key = 0;
        std::uint64_t data = 0;
        auto operator<=>(const Row&) const = default;
    };
    static_assert(sizeof(Row) == 16);

    // Interior kinds are 0x80..0x88; an exterior kind carries its grid over the kind without 0x80.
    [[nodiscard]] constexpr bool IsExterior(std::uint64_t key) noexcept { return (key & 0x80) == 0; }
    [[nodiscard]] constexpr std::uint8_t PluginByte(std::uint64_t key) noexcept
    {
        return static_cast<std::uint8_t>(key >> 56);
    }

    [[nodiscard]] std::vector<Row> ReadRows(const std::filesystem::path& path, std::string& error);

    // `<plugin> - Exterior.cdx`, any case: a conversion's exterior rows, which need the hooks whatever
    // [Precombines] bOverflowIndex says.
    [[nodiscard]] bool IsSidecarName(std::wstring_view filename) noexcept;
    [[nodiscard]] bool HasSidecar(const std::filesystem::path& dir);

    // CDX::Register's remap: a nonzero CELL high byte becomes the registering plugin's index.
    void AssignPlugin(std::span<Row> rows, std::uint8_t index) noexcept;

    // The rows CDX::Register keys to plugin `index`, sorted and unique. Rows for Fallout4.esm
    // CELLs (high byte 0) are left out: queries for them only ever reach the engine's tree.
    [[nodiscard]] std::vector<Row> PluginOwnRows(std::vector<Row> rows, std::uint8_t index);

    [[nodiscard]] std::uint32_t LevelsFor(std::size_t rows) noexcept;

    // Rows the engine's tree can still take before an insert needs a fourth level and crashes:
    // a fixed ceiling, and once the root is the third level, each free root slot is assumed to
    // hold three quarters of what the filled ones average, since inserts between existing keys
    // split nodes that appends would have filled.
    [[nodiscard]] std::size_t EngineHeadroom(std::size_t rows, std::uint32_t height, std::uint32_t rootChildren) noexcept;

    // Separators are the largest key under each child, as the engine's own splits write them.
    class Tree {
    public:
        // `rows` must be sorted. Fewer levels than `height` are padded with single-child roots so
        // the tree matches the engine's height. Returns an empty tree and sets `error` on failure.
        [[nodiscard]] static Tree Build(std::span<const Row> rows, std::uint32_t height, std::string& error);

        [[nodiscard]] void* Root() const noexcept { return root_; }
        [[nodiscard]] std::uint32_t Height() const noexcept { return height_; }
        [[nodiscard]] std::uint32_t Count() const noexcept { return count_; }
        [[nodiscard]] std::size_t Bytes() const noexcept { return pages_ * kPageSize; }

    private:
        std::unique_ptr<std::byte[]> storage_;
        std::size_t pages_ = 0;
        void* root_ = nullptr;
        std::uint32_t height_ = 0;
        std::uint32_t count_ = 0;
    };
}
