#pragma once
// Weapon type classes shared by B21 mods. WEAPON_TYPE is an ordinal, even though CommonLib stores it in TEnumSet:
// never classify it with CommonLib's bitwise helpers.
#include <cstdint>

#include <RE/W/WEAPON_TYPE.h>

namespace fusionframework::itemrules {

constexpr bool IsMeleeWeaponType(RE::WEAPON_TYPE type)
{
    return type == RE::WEAPON_TYPE::kOneHandSword || type == RE::WEAPON_TYPE::kOneHandDagger ||
        type == RE::WEAPON_TYPE::kOneHandAxe || type == RE::WEAPON_TYPE::kOneHandMace ||
        type == RE::WEAPON_TYPE::kTwoHandSword || type == RE::WEAPON_TYPE::kTwoHandAxe;
}

constexpr bool IsRangedWeaponType(RE::WEAPON_TYPE type)
{
    return type == RE::WEAPON_TYPE::kBow || type == RE::WEAPON_TYPE::kStaff || type == RE::WEAPON_TYPE::kGun;
}

// Only ranged weapons wear when fired. Melee weapons the engine also "fires" (the automatic
// Auto Axe) and gun bashes with no projectile wear through successful hits instead.
constexpr bool WearsWhenFired(RE::WEAPON_TYPE type, bool hasProjectile)
{
    return hasProjectile && IsRangedWeaponType(type);
}

// A ranged weapon's melee hit is always a bash, whatever flags the engine set on it.
constexpr bool IsBashHit(RE::WEAPON_TYPE type, bool meleeHit, bool bashFlagged)
{
    return bashFlagged || (meleeHit && IsRangedWeaponType(type));
}

constexpr bool SupportsWeaponCondition(RE::WEAPON_TYPE type, float damage)
{
    return IsMeleeWeaponType(type) || IsRangedWeaponType(type) ||
        (type == RE::WEAPON_TYPE::kHandToHand && damage > 0);
}

}  // namespace fusionframework::itemrules
