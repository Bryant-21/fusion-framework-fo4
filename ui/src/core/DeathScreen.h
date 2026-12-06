#pragma once
// Two states, no tweens: "Countdown" while the timer runs, "List" once it reaches 0.
#include <format>
#include <string>

namespace fusionui::core::death {
    enum class Frame { Countdown, List };

    inline Frame FrameFor(int seconds) { return seconds > 0 ? Frame::Countdown : Frame::List; }
    // Two digits ("05").
    inline std::string CountdownText(int seconds) { return std::format("{:02}", seconds < 0 ? 0 : seconds); }
}
