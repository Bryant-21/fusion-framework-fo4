#pragma once
// What to do about a weapon state that lasts (no engine includes), doctested in tests/fixes/hidden_weapon_tests.cpp.
#include <cstdint>

namespace fusionfixes::hiddenweapon {
// RE::WEAPON_STATE: 0 sheathed, 1 wants to draw, 2 drawing, 3 drawn, 4 wants to sheathe, 5 sheathing.
constexpr bool Drawing(std::uint32_t state) { return state == 1 || state == 2; }
constexpr bool Sheathing(std::uint32_t state) { return state == 4 || state == 5; }

// The longest draw is an injured super mutant's, 6.7 s; the longest other one 4.6 s, and no one takes 3 s to sheathe.
constexpr float LongestAnimation(std::uint32_t state) { return Drawing(state) ? 8.0F : 5.0F; }

enum class Step { kForget, kRestart, kWait, kAskAgain, kFinish };

// `asked`: this draw or sheathing has been asked for a second time. The engine itself repeats a wish (1, 4) every frame and
// may have good reason to wait with it, so a wish is only followed, never timed.
constexpr Step NextStep(std::uint32_t state, std::uint32_t before, float seconds, bool asked)
{
    if (!Drawing(state) && !Sheathing(state)) return Step::kForget;
    const bool wish = state == 1 || state == 4;
    if (wish && !asked) return Step::kForget;
    if (state != before) return Step::kRestart;
    if (wish || seconds < LongestAnimation(state)) return Step::kWait;
    return asked ? Step::kFinish : Step::kAskAgain;
}
}
