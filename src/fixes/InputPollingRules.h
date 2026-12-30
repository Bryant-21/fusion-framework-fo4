#pragma once

#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>

namespace fusionfixes::inputpolling {
    inline constexpr std::chrono::seconds kSearchEvery{ 1 };

    // The search also reports a controller that has just gone, so one that is still on record is never put off.
    constexpr bool SearchDue(std::int32_t a_controller, std::chrono::nanoseconds a_sinceSearch)
    {
        return a_controller != -1 || a_sinceSearch >= kSearchEvery;
    }

    // Keys pressed and released between two polls. The game compares the keys down now with those at the last poll and
    // sees no change, so such a key counts as down until a poll has seen it.
    template <std::size_t N>
    class TapKeeper {
    public:
        using Keys = std::bitset<N>;

        // The keys that are really down, for the game to put its report into.
        Keys BeforeReport(const Keys& a_down)
        {
            _held &= a_down;  // the game may have cleared its keys, as on losing the focus
            return a_down & ~_held;
        }

        Keys AfterReport(const Keys& a_polled, const Keys& a_before, const Keys& a_after)
        {
            const auto released = a_before & ~a_after & ~a_polled;
            _held = (_held & ~a_after) | released;
            _kept += released.count();
            return a_after | _held;
        }

        Keys AfterPoll(const Keys& a_down)
        {
            const auto down = a_down & ~_held;
            _held.reset();
            return down;
        }

        [[nodiscard]] bool Holding() const { return _held.any(); }
        [[nodiscard]] std::size_t Kept() const { return _kept; }

    private:
        Keys _held;
        std::size_t _kept = 0;
    };
}
