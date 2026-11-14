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
}
