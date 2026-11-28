#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

// Pure hand-casting rules (no RE:: types), moved from Northern Fables' CastRules.h; tested in fusionframework_tes_tests.
namespace fusionframework::tes::rules {

// The engine's launch angles for a direction, as CombatUtilities::GetAimAnglesFromVector: heading clockwise from +Y,
// pitch positive when looking down.
struct LaunchAngles {
    float heading{};
    float pitch{};
};
inline LaunchAngles AnglesAlong(float x, float y, float z)
{
    const float length = std::sqrt(x * x + y * y + z * z);
    return length > 0.0F ? LaunchAngles{ std::atan2(x, y), -std::asin(z / length) } : LaunchAngles{};
}

// Whether the mouse buttons go by `MouseAttack`: bare hands with a spell in either. A weapon keeps its own buttons:
// a spell slot stays set under a rifle, which then fired on the right button and cast on the left (in game,
// 2026-11-12). A spell beside a weapon held in one hand is B21_DualWield's, which knows the weapons that pair.
constexpr bool SpellsSplitMouse(bool bareRightHand, bool leftSpell, bool rightSpell)
{
    return bareRightHand && (leftSpell || rightSpell);
}

// The attack event a mouse button's press goes on as while `SpellsSplitMouse`: the left button (0) is the
// left hand's, the right button (1) the right hand's, the rule B21_DualWield has for two guns (user, 2026-11-11; a
// spell in the right hand alone too: the user's right click punched instead of casting it). The engine has it the
// other way round, the right hand on the left button. Empty: not a mouse attack button, the event stays as it is. A
// controller's triggers already sit on the hands' own sides.
constexpr std::string_view MouseAttack(std::int32_t button, std::string_view event)
{
    if (event != "PrimaryAttack" && event != "SecondaryAttack") return {};
    return button == 0 ? "SecondaryAttack" : button == 1 ? "PrimaryAttack" : std::string_view{};
}

}  // namespace fusionframework::tes::rules
