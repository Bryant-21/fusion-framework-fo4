#pragma once

#include <cmath>
#include <cstdint>
#include <string_view>

// Pure hand-casting rules (no RE:: types); tested in fusionframework_tes_tests.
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

// A hand x, y, z away from the point `body` was aimed from: its angles to the spot that line reaches at `distance`.
inline LaunchAngles AnglesFromHand(LaunchAngles body, float distance, float x, float y, float z)
{
    const float level = std::cos(body.pitch) * distance;
    return AnglesAlong(std::sin(body.heading) * level - x, std::cos(body.heading) * level - y, -std::sin(body.pitch) * distance - z);
}

// Whether the mouse buttons go by `MouseAttack`: bare hands with a spell in either. A weapon keeps its own buttons:
// a spell slot stays set under a rifle, which would fire on the right button and cast on the left. A spell beside a
// weapon held in one hand is B21_DualWield's, which knows the weapons that pair.
constexpr bool SpellsSplitMouse(bool bareRightHand, bool leftSpell, bool rightSpell)
{
    return bareRightHand && (leftSpell || rightSpell);
}

// The attack event a mouse button's press goes on as while `SpellsSplitMouse`. The left button (0) is the left
// hand's and the right button (1) the right hand's. This is B21_DualWield's rule for two guns, and for a spell in the
// right hand alone, so a right click casts instead of punching. The engine has it the other way round, with the right
// hand on the left button, and `swapped` ([Controls] bSwapMouseButtons) keeps that. Empty means the button is not a
// mouse attack button and the event stays as it is. A controller's triggers already sit on the hands' own sides.
constexpr std::string_view MouseAttack(std::int32_t button, std::string_view event, bool swapped = false)
{
    if (event != "PrimaryAttack" && event != "SecondaryAttack") return {};
    if (button != 0 && button != 1) return {};
    return (button == 0) != swapped ? "SecondaryAttack" : "PrimaryAttack";
}

}  // namespace fusionframework::tes::rules
