#pragma once

#include <cstdint>
#include <optional>

namespace fusionfixes::autocalchealth {
// The engine's narrowing of each term: cvttss2si to int32, then a 16-bit move.
inline std::int16_t Narrow(float a_value)
{
    return static_cast<std::int16_t>(static_cast<std::int32_t>(a_value));
}

// TESNPC::AutoCalcSkillsAttributes stores int16(npc + race + level bonus) with every term narrowed to 16 bits, so
// health above 32767 wraps negative. The bonus is recovered from the stored value (congruent to the narrowed sum
// modulo 2^16, and small enough to be exact), so the game setting that scales it never matters.
// The true total when the stored value wrapped; nothing when it already holds it, as for every vanilla actor.
inline std::optional<float> UnwrappedHealth(float a_npcHealth, float a_raceHealth, std::int16_t a_stored)
{
    const auto bonus = static_cast<std::int16_t>(a_stored - Narrow(a_npcHealth) - Narrow(a_raceHealth));
    // Compared in the engine's own integer terms: a fractional sheet value that fits is no wrap.
    const auto sum = static_cast<std::int32_t>(a_npcHealth) + static_cast<std::int32_t>(a_raceHealth) + bonus;
    if (sum == a_stored)
        return std::nullopt;
    return a_npcHealth + a_raceHealth + static_cast<float>(bonus);
}
}
