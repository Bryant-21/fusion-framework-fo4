#pragma once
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
