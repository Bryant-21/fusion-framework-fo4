#pragma once
// Pure left-hand rules (no engine includes), doctested in tests/services_tests.cpp.
#include <cstdint>

namespace fusionframework::lefthand {
// FO4 culls both weapon bones on every equip (bit 0x2 of MiddleHighProcessData::weaponCullCounter); only
// WeaponHandlerHelper::WeaponDrawHandler (the graph's weaponDraw event) clears it. A left equip while drawn gets no
// such event, so both weapons stayed hidden. Clear the bit only once the weapon state is kDrawn (3): the animation
// cull bit (0x1) and the general counter stay the graph's.
constexpr bool StuckSwitchCull(std::uint32_t weaponState, std::uint8_t cullCounter)
{
    return weaponState == 3 && (cullCounter & 0x2) != 0;
}

// An unequip of the weapon the left hand holds that does not name the LeftHand slot (the Pip-Boy's equip toggle, a
// script) stops halfway in the engine: index 1 cleared, the worn flag and the 3D left, and no new offhand would take
// (user, 2026-11-14). It goes through the left hand's own unequip instead. With the same form in the right hand the
// request is ambiguous and stays the engine's.
constexpr bool RedirectsUnequip(bool leftHolds, bool rightHolds, bool namesLeftSlot)
{
    return leftHolds && !rightHolds && !namesLeftSlot;
}

// The left-hand key (or the favorites wheel) on an item: the designated item the left hand holds is put away and the
// designation cleared; any other press designates the item and puts it in the hand. `held` is what the left hand holds
// now, not remembered: a designated gun the Pip-Boy, a right-hand switch, a sale or a drop took out of the hand took
// two presses to put back, the first clearing the stale designation (user, 2026-11-15).
constexpr bool PressClears(bool designated, bool held)
{
    return designated && held;
}
}
