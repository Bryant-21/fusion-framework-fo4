#pragma once
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace fusionui::core::pauserows {
    struct Wanted {
        std::string id, label;
        bool shown{}, enabled{};
        bool operator==(const Wanted&) const = default;
    };

    struct Fit {
        std::uint32_t rows{};  // row clips the list needs; rows past them scroll
        double height{};       // the border that holds them
        double lift{};         // how far up the list must move to end on the screen
    };

    // The list drops the rows it has no clip or no height for, and QUIT is the last row, so it is the first to go.
    // top: where the list starts on the menu's 720-line stage. The rows stay inside its 5% safe area.
    inline Fit FitRows(std::uint32_t rows, double rowHeight, double spacing, double top) {
        constexpr double kSafeTop = 36, kSafeBottom = 684;
        const auto room = static_cast<std::uint32_t>((kSafeBottom - kSafeTop - 1 + spacing) / (rowHeight + spacing));
        rows = std::min(rows, room);
        const double height = rows * rowHeight + (rows - 1) * spacing + 1;  // the list's own scroll sum needs it a little larger
        return {rows, height, std::max(0.0, top + height - kSafeBottom)};
    }

    // The menu's script rebuilds its list without telling anyone, and a rebuilt list has lost our rows. Checking only those
    // tells whether the full walk must run again.
    class Settled {
    public:
        void Store(const void* movie, std::uint32_t count, std::vector<Wanted> wanted, std::vector<std::optional<std::uint32_t>> at) {
            movie_ = movie;
            count_ = count;
            wanted_ = std::move(wanted);
            at_ = std::move(at);
        }
        void Clear() { movie_ = nullptr; }

        template <class IsOurs>
        bool Holds(const void* movie, std::uint32_t count, const std::vector<Wanted>& wanted, IsOurs isOurs) const {
            if (!movie_ || movie != movie_ || count != count_ || wanted != wanted_) return false;
            for (std::size_t i = 0; i < at_.size(); ++i)
                if (at_[i] && !isOurs(*at_[i], wanted_[i].id)) return false;
            return true;
        }

    private:
        const void* movie_{};
        std::uint32_t count_{};
        std::vector<Wanted> wanted_;
        std::vector<std::optional<std::uint32_t>> at_;  // per wanted row, where ours is
    };
}
