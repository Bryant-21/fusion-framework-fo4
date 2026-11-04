#pragma once
// Engine-side item facts shared by B21 mods: which weapons and armor carry a condition, and a stack's health.
#include "fusionframework/WeaponTypes.h"

#include <algorithm>
#include <cmath>

namespace fusionframework::itemrules {

// Playable weapons that hit or shoot, and playable armor with a rating or health.
inline bool IsEligibleEquipment(const RE::TESBoundObject* object)
{
    if (!object) return false;
    if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
        return !weapon->IsBoundWeapon() && !weapon->IsEmbeddedWeapon() &&
            !weapon->weaponData.flags.any(RE::WEAPON_FLAGS::kNotPlayable, RE::WEAPON_FLAGS::kNonHostile) &&
            SupportsWeaponCondition(*weapon->weaponData.type, weapon->weaponData.attackDamage);
    }
    if (const auto* armor = object->As<RE::TESObjectARMO>())
        return armor->GetPlayable(nullptr) && (armor->armorData.rating > 0 || armor->armorData.health > 0 ||
            (armor->armorData.damageTypes && !armor->armorData.damageTypes->empty()));
    return false;
}

// The stack's ExtraHealth (0..2, overrepair above 1), or 1 without one.
inline float InstanceHealth(const RE::ExtraDataList* extra)
{
    const auto* health = extra ? extra->GetByType<RE::ExtraHealth>() : nullptr;
    return health && std::isfinite(health->health) ? std::clamp(health->health, 0.0F, 2.0F) : 1.0F;
}

}  // namespace fusionframework::itemrules
