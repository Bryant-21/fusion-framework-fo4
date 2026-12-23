#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

namespace fusionfixes::storehudcolors {
    using Colors = std::array<std::uint64_t, 9>;

    // The player's colors while the game has its own white in their place.
    class Kept {
    public:
        // A second call before Return would keep the game's white.
        void Keep(const Colors& a_now)
        {
            if (!own_)
                own_ = a_now;
        }
        std::optional<Colors> Return() { return std::exchange(own_, std::nullopt); }
        std::optional<std::uint64_t> Own(std::size_t a_index) const
        {
            return own_ && a_index < own_->size() ? std::optional{ (*own_)[a_index] } : std::nullopt;
        }

    private:
        std::optional<Colors> own_;
    };
}
