#pragma once
#include <cstdint>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::perf {
    inline constexpr const char* kFrameMs = "fusionui.frame.ms";
    inline constexpr const char* kFrameFps = "fusionui.frame.fps";
    inline constexpr const char* kGpuMs = "fusionui.gpu.ms";
    inline constexpr const char* kCpuPercent = "fusionui.cpu.percent";
    inline constexpr const char* kRamMb = "fusionui.mem.ram_mb";
    inline constexpr const char* kVramMb = "fusionui.mem.vram_mb";

    std::string_view OwnerOf(std::string_view id);
    // Ids are stored in comma lists and CSV headers: printable ASCII without commas, quotes or spaces.
    bool ValidId(std::string_view id);

    struct Stats {
        double average{}, minimum{}, maximum{}, p50{}, p99{};
        std::size_t samples{};
    };
    // q in [0, 1]; nearest-rank on a copy. Empty input gives 0.
    double Percentile(std::span<const float> values, double q);
    Stats Compute(std::span<const float> values);

    struct Lows {
        double low1Fps{}, low01Fps{};
    };
    Lows FrameLows(std::span<const float> frameMs);

    std::vector<std::string> SplitList(std::string_view text);
    std::string JoinList(const std::set<std::string>& items);

    class PinOverrides {
    public:
        bool IsPinned(const std::string& id, bool headline) const;
        bool Set(const std::string& id, bool headline, bool pinned);
        void Load(std::string_view pinnedList, std::string_view unpinnedList);
        std::string PinnedList() const { return JoinList(pinned_); }
        std::string UnpinnedList() const { return JoinList(unpinned_); }

    private:
        std::set<std::string> pinned_, unpinned_;
    };

    struct PinView {
        std::string_view id, owner;
        bool pinned{};
    };
    struct OverlayRow {
        std::size_t index{};
        bool header{};
    };
    // Frame time and FPS sit in the headline and are never repeated.
    std::vector<OverlayRow> PinnedRows(std::span<const PinView> metrics);

    std::uint32_t OverlayColumns(float available, float columnWidth);
    std::size_t RowsPerColumn(std::size_t lines, std::uint32_t columns);

    // A scrolling list's height. Inside a parent that grows to fit its content the room
    // left reported to a fill-the-rest child grows with it every frame, so the list is
    // held to a share of the screen.
    inline constexpr float kListViewportShare = 0.6F;
    float BoundedListHeight(float available, float viewportHeight, float minHeight);

    // Only finished slots on a fixed time grid are returned (`end` rounds down to a slot edge). A history
    // shorter than the window starts at its first whole slot, so the result can be shorter than `bins`
    // and the plot still spans its box. An empty slot holds the value before it. Empty when no sample is in.
    std::vector<float> BinByTime(std::span<const float> values, std::span<const double> times, double end, double window,
                                 std::size_t bins);
    inline constexpr double kGraphWindowSeconds = 10.0;
    inline constexpr std::size_t kGraphBins = 600;
    float GraphTop(float maximum, float step);

    const char* UnitName(std::uint32_t unit);
    std::string FormatValue(double value, std::uint32_t unit);
}
