#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace fusionfixes::freezereporter {
    struct Sample {
        double now = 0;            // seconds
        std::int64_t round = 0;    // changes with every round of the game's main loop; 0 before the first
        std::int64_t picture = 0;  // changes with every picture shown, the loading screen's too
        bool active = false;       // the game's window is the active one
        bool debugged = false;
    };

    struct Limits {
        double frozen = 10;
        // The loading screen has its own thread, but the game shows nothing for a while before and after it.
        double frozenWhileLoading = 60;
        double endlessLoading = 300;
        // One frame can show its picture this long after its round began.
        double sameFrame = 1.5;
        // The watcher itself did not run: the computer slept or the whole game was paused.
        double watcherAway = 5;
    };

    struct Freeze {
        double seconds = 0;
        bool loading = false;
    };

    class Watch {
    public:
        explicit Watch(const Limits& a_limits = {}) : limits_(a_limits) {}

        // The freeze to report now, once for each time the main loop stops.
        std::optional<Freeze> Look(const Sample& a_sample)
        {
            const bool away = a_sample.now - looked_ > limits_.watcherAway;
            looked_ = a_sample.now;
            const bool ran = a_sample.round != round_;
            if (ran) {
                reported_ = false;
                // A game that has frozen no longer learns that it lost the window, and Windows puts another one in its place.
                active_ = a_sample.active;
            }
            if (ran || away || a_sample.debugged) {
                round_ = a_sample.round;
                picture_ = a_sample.picture;
                roundAt_ = pictureAt_ = a_sample.now;
                loading_ = false;
                return std::nullopt;
            }
            if (a_sample.picture != picture_) {
                picture_ = a_sample.picture;
                pictureAt_ = a_sample.now;
                loading_ = loading_ || a_sample.now - roundAt_ > limits_.sameFrame;
            }
            if (!round_ || !active_ || reported_)
                return std::nullopt;
            const double seconds = a_sample.now - roundAt_;
            if (a_sample.now - pictureAt_ < (loading_ ? limits_.frozenWhileLoading : limits_.frozen) && seconds < limits_.endlessLoading)
                return std::nullopt;
            reported_ = true;
            return Freeze{ seconds, loading_ };
        }

    private:
        Limits limits_;
        std::int64_t round_ = 0;
        std::int64_t picture_ = 0;
        double looked_ = 0;
        double roundAt_ = 0;
        double pictureAt_ = 0;
        bool active_ = false;
        bool loading_ = false;
        bool reported_ = false;
    };

    struct Wait {
        std::uint32_t thread = 0;
        std::uint32_t owner = 0;
    };

    // How many threads wait for each other in a ring that starts at a_thread; 0 if none. A ring is found from its lowest
    // thread id only, so each is reported once.
    inline std::size_t RingFrom(std::span<const Wait> a_waits, std::uint32_t a_thread)
    {
        auto at = a_thread;
        for (std::size_t steps = 1; steps <= a_waits.size(); ++steps) {
            const Wait* wait = nullptr;
            for (const auto& candidate : a_waits)
                if (candidate.thread == at)
                    wait = &candidate;
            if (!wait || wait->owner < a_thread)
                return 0;
            if (wait->owner == a_thread)
                return steps;
            at = wait->owner;
        }
        return 0;
    }
}
