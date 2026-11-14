#pragma once

#include <algorithm>
#include <cmath>

namespace fusionframework::tes::rules {
enum class CostPhase { Charge, Sustain, Release };

inline bool UsesResource(CostPhase phase, int castingType, int castingSource, float chargeTime)
{
    if (castingSource == 3 || castingType == 0) return false;
    if (phase == CostPhase::Sustain) return castingType == 2;
    return castingType == 1 && (phase == CostPhase::Charge ? chargeTime > 0.0F : chargeTime <= 0.0F);
}

struct RegenResult {
    float restored{};
    float delay{};
};

inline RegenResult Regenerate(float seconds, float damaged, float maximum, float rate, float multiplier, float combatMultiplier, bool inCombat,
    bool casting, float delay, float resetDelay)
{
    if (!std::isfinite(seconds) || seconds <= 0.0F) return {0.0F, std::max(delay, 0.0F)};
    if (casting) return {0.0F, std::max(resetDelay, 0.0F)};
    const float elapsed = std::max(0.0F, seconds - std::max(0.0F, delay));
    const float remainingDelay = std::max(0.0F, delay - seconds);
    const float amount = maximum * std::max(rate, 0.0F) * 0.01F * std::max(multiplier, 0.0F) * 0.01F *
        (inCombat ? std::max(combatMultiplier, 0.0F) : 1.0F) * elapsed;
    return {std::isfinite(amount) ? std::clamp(amount, 0.0F, std::max(0.0F, -damaged)) : 0.0F, remainingDelay};
}
}
