#pragma once
// Address Library ids CommonLibF4 does not name (OG 1.10.163, AE 1.11.x).
#include <REL/Relocation.h>

namespace fusionframework::ids {
namespace Explosion {
    inline constexpr REL::VariantID SpawnExplosion{ 1013178, 2236642 };
}
namespace CharacterCreation {
    // Moved from Tales (in-game proven there): the chargen utility pair (object, busy flag), its sex switch and
    // LooksMenu's bone-region rebuild.
    inline constexpr REL::VariantID ChargenUtils{ 933771, 4803944 };
    inline constexpr REL::VariantID ChangeSex{ 723837, 2227266 };
    inline constexpr REL::VariantID InitializeBoneRegions{ 513878, 2223356 };
}
namespace Damage {
    // void ActorUtils::CalculateDamageTypeResistances(Actor*): rebuilds the typed resistances from the
    // race/class/base property sheets and worn armor on equip, unequip, drop and FinishLoadGame.
    inline constexpr REL::VariantID CalculateDamageTypeResistances{ 886654, 2227187 };
    // float HitData::DetermineCriticalDamage(): all three callers (melee, projectile and weapon-explosion
    // InitializeHitData) read healthDamage right after it. AE matched by body and callers on 1.11.221/240.
    inline constexpr REL::VariantID DetermineCriticalDamage{ 470088, 2236866 };
    // HitData::CollectDamage's per-damage-type lambda: (capture*, TESForm* type, uint32 value), capture =
    // {NiPointer<Actor>* target, float* damageMult, HitData*, NiPointer<Actor>* aggressor}.
    inline constexpr REL::VariantID CollectDamageType{ 308245, 2236870 };
}
// Fusion Fixes (src/fixes); each is byte-verified before patching.
namespace CombatPathingAE {
    // Next-gen only (absent from the OG database); docs/fixes/combat-attack-location.md.
    inline constexpr REL::ID FindAttackLocationFlood{ 2240643 };
}
namespace InteriorCell {
    // TESObjectCELL::CalcRefCenterPoint's calcMinMaxFunc lambda (1.10.155 PDB); docs/fixes/interior-coordinate-limit.md.
    inline constexpr REL::VariantID CalcRefCenterMinMax{ 1486690, 2200549 };
}
namespace Conditions {
    // TESCondition::IsTrue(ConditionCheckParams&); docs/fixes/STORY_CONDITION_SCOPE.md.
    inline constexpr REL::VariantID IsTrueScoped{ 743921, 2211990 };
}
}
