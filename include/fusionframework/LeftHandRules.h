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
// script) stops halfway in the engine. Index 1 is cleared, the worn flag and the 3D stay, and no new offhand would
// take. It goes through the left hand's own unequip instead. With the same form in the right hand the request is
// ambiguous and stays the engine's.
constexpr bool RedirectsUnequip(bool leftHolds, bool rightHolds, bool namesLeftSlot)
{
    return leftHolds && !rightHolds && !namesLeftSlot;
}

// The left-hand key (or the favorites wheel) on an item. If the item is the designated one and the left hand holds it,
// it is put away and the designation cleared. Any other press designates the item and puts it in the hand. `held` is
// what the left hand holds now, not a remembered value. Otherwise a designated gun that left the hand (the Pip-Boy, a
// right-hand switch, a sale or a drop) would take two presses to put back, the first clearing the stale designation.
constexpr bool PressClears(bool designated, bool held)
{
    return designated && held;
}
}
