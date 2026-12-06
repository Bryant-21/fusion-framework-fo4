#pragma once
#include "fusionui/Abi.h"
#include "core/PadCursor.h"

#include <vector>

namespace fusionui::client {
    class PadPointer {
    public:
        struct Result {
            bool active{};
            bool moved{};
            float x{};
            float y{};
        };

        explicit PadPointer(bool enabled = true) : enabled_(enabled) {}
        Result Process(const FUSIONUI_Frame& frame, const core::PadCursorTuning& tuning, std::vector<FUSIONUI_Event>& out);
        void Reset();

    private:
        bool enabled_;
        bool active_{};
        bool aIsMouse_{};
        core::Vec2f pos_{};
        core::Vec2f stick_{};
    };
}
