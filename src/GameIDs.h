#pragma once
// Address Library ids CommonLibF4 does not name (OG 1.10.163, AE 1.11.x).
#include <REL/Relocation.h>

namespace fusionframework::ids {
namespace Explosion {
    inline constexpr REL::VariantID SpawnExplosion{ 1013178, 2236642 };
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
}
