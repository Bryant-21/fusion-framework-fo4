#pragma once

namespace RE {
class Actor;
class TESObjectWEAP;
}

namespace fusionframework::tes::hands {
// Game thread, kGameDataReady or later: hand casting runs from now on unless [HandCasting] bEnabled is off. Once; true
// while it runs.
bool Activate();
// Game thread: one cast of the staff's enchantment from the actor's right hand at its combat target (none: straight
// ahead), paid from the staff's charge. Skipped while that caster runs a cast of its own.
void CastStaff(RE::Actor& actor, const RE::TESObjectWEAP& staff);
// kPreLoadGame / kNewGame: forgets every actor and caster, whose addresses the next game reuses.
void Reset();
}
