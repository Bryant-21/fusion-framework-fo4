#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>

namespace fusionfixes::scene {
    // How far from the camera the visibility files are read in their fine version. The game's towns with a value of their
    // own have 2048 or 4096; the shipped setting is 768. Past 2048 the search costs more than the objects it saves.
    inline constexpr float kFineReach = 2048.0F;

    constexpr float FineReach(float a_games, bool a_on) { return a_on ? std::max(a_games, kFineReach) : a_games; }

    inline constexpr std::int64_t kMostTinyPixels = 64;

    // The part of the picture an object has to cover, counted on 1920 x 1080 so that every resolution hides the same ones.
    constexpr float SmallestShare(std::int64_t a_pixels)
    {
        return static_cast<float>(std::clamp<std::int64_t>(a_pixels, 0, kMostTinyPixels)) / (1920.0F * 1080.0F);
    }

    // The game's answer about a cell's merged scenery: 0 is there, 6 on its way, 1 nothing there and nothing on its way.
    // Waiting for the load queue cannot help the last one. Before the cell is attached nobody has asked for it yet.
    constexpr bool NeverComes(std::uint32_t a_state, bool a_attached) { return a_state == 1 && a_attached; }

    // A lamp that passed the game's test but has faded out completely.
    inline constexpr std::uint32_t kLampLeftOut = 255;
    constexpr bool FadedOut(std::uint32_t a_result, float a_fade) { return a_result != kLampLeftOut && a_fade <= 0.0F; }

    struct Dropped {
        bool draws = false;         // a list of recorded draws was full
        std::uint32_t depths = 0;   // objects past the end of the fullest early-depth list

        explicit operator bool() const { return draws || depths != 0; }
    };

    // The game writes the frame's number on overflow, and keeps counting past the end of its early-depth lists.
    class DropWatch {
    public:
        static constexpr std::uint32_t kDepthList = 0x4000;

        Dropped Frame(std::uint32_t a_overflowFrame, std::span<const std::uint32_t> a_depthCounts)
        {
            Dropped dropped;
            dropped.draws = _overflowFrame && *_overflowFrame != a_overflowFrame;
            _overflowFrame = a_overflowFrame;
            const auto most = std::ranges::max(a_depthCounts);
            dropped.depths = most > kDepthList ? most - kDepthList : 0;
            return dropped;
        }

    private:
        std::optional<std::uint32_t> _overflowFrame;
    };
}
