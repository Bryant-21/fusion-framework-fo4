#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

// Pure bow rules (no RE:: types), moved from Northern Fables: arrow/bolt choice (the recovered RidingAmmoRules.h) and the
// Skyrim stagger formulas (the recovered BowStaggerRules.h). Animation types are Skyrim WEAP DNAM's: 7 bow, 9 crossbow.
namespace fusionframework::tes::rules {

struct AmmoCandidate {
    std::uintptr_t identity;
    std::uint32_t count;
    float damage;
    bool nonBolt;
    bool equipped;
};

inline bool AmmoCompatible(std::uint8_t weaponType, bool nonBolt)
{
    return (weaponType == 7 && nonBolt) || (weaponType == 9 && !nonBolt);
}

// Keep the ammo already loaded, else the stack the player equipped in the Pip-Boy, else Skyrim's auto-equip pick
// (lowest damage, first on ties).
inline const AmmoCandidate* SelectAmmo(std::span<const AmmoCandidate> candidates, std::uint8_t weaponType, std::uintptr_t current)
{
    const AmmoCandidate* selected{};
    const AmmoCandidate* equipped{};
    for (const auto& candidate : candidates) {
        if (!candidate.count || !std::isfinite(candidate.damage) || candidate.damage < 0 || !AmmoCompatible(weaponType, candidate.nonBolt)) continue;
        if (candidate.identity == current) return &candidate;
        if (candidate.equipped && !equipped) equipped = &candidate;
        if (!selected || candidate.damage < selected->damage) selected = &candidate;
    }
    return equipped ? equipped : selected;
}

// FO4's combat inventory pairs a ranged weapon only with the AMMO it names. A converted bow names one base arrow while
// Skyrim's archers carry any arrow, so the bow is paired with the one carried ammo SelectAmmo would load, unless that is
// its own (the engine pairs it then): one combat item per bow.
inline bool PairsCombatAmmo(std::span<const AmmoCandidate> carried, std::uint8_t weaponType, std::uintptr_t own, std::uintptr_t ammo)
{
    const auto* pick = SelectAmmo(carried, weaponType, own);
    return ammo != own && pick && pick->identity == ammo;
}

struct StaggerSettings {
    float massBase = 0.0F, massMult = 1.0F, playerMassMult = 2.0F, massOffsetBase = 3.0F, massOffsetMult = 0.15F;
    float blockShieldBase = 1.0F, blockShieldMult = -0.005F, blockBase = 0.5F, blockMult = 0.005F;
    float oneHandedArmor = 10.0F, twoHandedArmor = 15.0F, bowArmor = 5.0F, daggerArmor = 5.0F;
};

// fStagger*WeapAR for a blocking weapon of Skyrim animation type `type`.
inline float WeaponBlockArmor(const StaggerSettings& s, std::uint8_t type)
{
    switch (type) {
    case 1: case 3: case 4: return s.oneHandedArmor;
    case 2: return s.daggerArmor;
    case 5: case 6: return s.twoHandedArmor;
    case 7: case 9: return s.bowArmor;
    default: return 0.0F;
    }
}

inline float StaggerMagnitude(const StaggerSettings& s, float weaponStagger, float attackMultiplier, float bonus, float mass, bool player,
    bool blocking, float blockArmor, float blockSkill)
{
    const float scaledMass = player ? mass * s.playerMassMult : mass;
    const float denominator = s.massBase + s.massMult * scaledMass;
    const float multiplier = std::abs(denominator) > 0.0001F ? 1.0F / denominator : 1.0F;
    float magnitude = weaponStagger * attackMultiplier * multiplier + bonus - std::max((scaledMass - s.massOffsetBase) * s.massOffsetMult, 0.0F);
    if (magnitude > 0.0F && blocking) {
        const float resistance = blockArmor * s.blockShieldMult + s.blockShieldBase + blockSkill * s.blockMult + s.blockBase +
            std::max((mass - s.massOffsetBase) * s.massOffsetMult, 0.0F);
        magnitude = std::max(magnitude - resistance, 0.0F);
    }
    return magnitude;
}

// Native reaction/hit magnitudes of 1 (small) are where the fractional Skyrim value is carried.
inline bool UsesFractionalMagnitude(std::int32_t reaction, std::int32_t hitMagnitude)
{
    return reaction == 1 && hitMagnitude == 1;
}

inline float BlockDrain(float original, float magnitude, float staggerMultiplier)
{
    return original + (magnitude - 1.0F) * staggerMultiplier;
}

}  // namespace fusionframework::tes::rules
