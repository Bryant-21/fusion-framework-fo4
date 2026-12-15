#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace fusionfixes::legacytravel {
    // Which actors have stopped getting closer to where their Travel sends them.
    class StalledActors {
    public:
        using Clock = std::chrono::steady_clock;
        static constexpr float kProgress = 4.0F;
        static constexpr auto kStall = std::chrono::seconds(2);
        static constexpr auto kForget = std::chrono::seconds(15);  // longer than a blocked actor's wait

        // Called while the actor's Travel runs; a_distance is what is left to its destination. True once per stall, so
        // a Travel that starts over walks on as soon as the way is free.
        bool Stalled(std::uint32_t a_actor, std::uint32_t a_package, float a_distance, Clock::time_point a_now)
        {
            std::scoped_lock lock(_mutex);
            auto& seen = _seen[a_actor];
            if (seen.package != a_package || a_now - seen.last > kForget || a_distance < seen.closest - kProgress)
                seen = { a_package, a_distance, a_now, a_now };
            seen.last = a_now;
            if (a_now - seen.since < kStall)
                return false;
            _seen.erase(a_actor);
            return true;
        }

    private:
        struct Seen {
            std::uint32_t package = 0;
            float closest = 0.0F;
            Clock::time_point since, last;
        };
        std::mutex _mutex;  // AI runs on several threads
        std::unordered_map<std::uint32_t, Seen> _seen;
    };
}
