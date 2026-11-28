#pragma once
#include <cstdint>

namespace fusionframework::tes::rules {
constexpr bool EquipShield(bool player, bool drawn, bool oneHanded, bool leftOccupied, bool shieldEquipped)
{
    return !player && drawn && oneHanded && !leftOccupied && !shieldEquipped;
}

// FO4 kept Skyrim's block flag: blockStart sets wantBlocking for an actor holding a shield, and only an accepted blockStop
// clears it. True once the flag has been set while the graph was not blocking for `grace` seconds; `staleSince` < 0 while
// the two agree.
constexpr bool StaleBlock(float& staleSince, bool wantBlocking, bool graphBlocking, float now, float grace)
{
    if (!wantBlocking || graphBlocking) {
        staleSince = -1.0F;
        return false;
    }
    if (staleSince < 0.0F) staleSince = now;
    return now - staleSince >= grace;
}

// Equip trace: every equip while an actor's count is young, then one in 25, so a looping guard can't flood the log.
constexpr bool TraceEquip(std::uint32_t count)
{
    return count < 30 || count % 25 == 0;
}
}
