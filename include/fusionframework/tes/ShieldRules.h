#pragma once

namespace fusionframework::tes::rules {
constexpr bool EquipShield(bool player, bool drawn, bool oneHanded, bool leftOccupied, bool shieldEquipped)
{
    return !player && drawn && oneHanded && !leftOccupied && !shieldEquipped;
}
}
