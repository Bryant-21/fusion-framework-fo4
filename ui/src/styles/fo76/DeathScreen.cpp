#include "styles/fo76/DeathScreen.h"
#include "styles/Controls.h"
#include "fusionui/fo76/Theme.h"
#include "styles/fo76/HudDraw.h"

namespace fusionui::fo76::death {
    void Draw(const Model& m, float alpha) {
        using namespace hud::draw;
        fo4::hud::Anchor(fo4::hud::Edge::Center);
        if (core::death::FrameFor(m.seconds) == core::death::Frame::Countdown) {
            // Black at 127 / 255 from y 834 down, across the whole screen.
            const ImVec2 size = ImGui::GetIO().DisplaySize;
            fo4::Canvas()->AddRectFilled({0.0F, fo4::Stage(0.0F, 834.0F).y}, size, Fade(IM_COL32(0, 0, 0, 127), alpha));
            FilteredCaps(kTextShadow, 959.8F, 883.5F, 41.2F, m.title, theme::Hud(m.titleColor), alpha, true, Align::Center);
            FilteredCaps(kTextShadow, 958.9F, 947.4F, 63.3F, core::death::CountdownText(m.seconds), theme::Hud(m.ink), alpha, true, Align::Center);
            return;
        }
        // The button hint shows only outside the Countdown frame.
        const fo4::Hint hint{FUSIONUI_PAD_A, "Space", m.hint.c_str()};
        styles::controls::ScreenHints({&hint, 1}, theme::Hud(m.ink), false);
    }
}
