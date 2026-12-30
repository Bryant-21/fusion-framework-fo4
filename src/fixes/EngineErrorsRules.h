#pragma once

#include <algorithm>
#include <array>
#include <cstdint>

namespace fusionfixes {
    // The game cuts the difference to a whole number, so two layers less than one unit apart count as equally deep.
    inline int LayerOrder(float a_left, float a_right) { return (a_left > a_right) - (a_left < a_right); }

    struct GameDate {
        int year = 0;
        int month = 0;  // 1 to 12
        int day = 0;
        float hour = 0;

        // The date as the game packs it beside the hour a line was said.
        static GameDate Unpack(std::uint32_t a_date, float a_hour)
        {
            return { static_cast<int>(a_date >> 13 & 0x3FFF), static_cast<int>(a_date >> 9 & 0xF), static_cast<int>(a_date & 0x1FF), a_hour };
        }
    };

    inline double HoursBetween(const GameDate& a_from, const GameDate& a_to)
    {
        constexpr std::array kDaysBefore{ 0, 31, 59, 90, 120, 151, 181, 212, 243, 273, 304, 334 };
        const auto day = [&](const GameDate& a_date) { return a_date.year * 365 + kDaysBefore[std::clamp(a_date.month, 1, 12) - 1] + a_date.day; };
        return (day(a_to) - day(a_from)) * 24.0 + a_to.hour - a_from.hour;
    }

    // The game's own test for a line that may be said again. It takes a day for 23 hours, so an end after 23:00 comes an hour
    // late, or never when it asks for 24:00 or later.
    inline bool GameFreesLine(const GameDate& a_said, float a_resetHours, const GameDate& a_now)
    {
        const float end = a_said.hour + a_resetHours;
        const bool laterDate = a_now.day > a_said.day || a_now.month > a_said.month || a_now.year > a_said.year;
        if (end > 23.0F)
            return laterDate && a_now.hour >= end - 23.0F;
        return laterDate ? a_now.hour <= end : a_now.hour >= end;
    }

    inline bool LineOverdue(const GameDate& a_said, float a_resetHours, const GameDate& a_now)
    {
        return HoursBetween(a_said, a_now) >= a_resetHours && !GameFreesLine(a_said, a_resetHours, a_now);
    }

    // The hour that makes the game's test free a line whose packed date is 0.
    inline float FreedHour(float a_resetHours, float a_hourNow) { return (a_hourNow < 12.0F ? 22.5F : 24.0F) - a_resetHours; }
}
