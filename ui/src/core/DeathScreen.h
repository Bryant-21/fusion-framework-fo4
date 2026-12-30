#pragma once
// Two states, no tweens: "Countdown" while the timer runs, "List" once it reaches 0. A negative timer is the title alone.
#include <format>
#include <string>

namespace fusionui::core::death {
    enum class Frame { Countdown, List };

    inline Frame FrameFor(int seconds) { return seconds != 0 ? Frame::Countdown : Frame::List; }
    // Two digits ("05"); none for the title alone.
    inline std::string CountdownText(int seconds) { return seconds < 0 ? std::string{} : std::format("{:02}", seconds); }
}
