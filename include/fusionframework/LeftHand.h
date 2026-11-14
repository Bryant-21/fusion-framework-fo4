#pragma once
// The left hand of FO4's human actors. FO4 kept Skyrim's left-weapon path: a weapon in the LeftHand slot is equip
// index 1, its 3D is biped object 29 on the WeaponLeft bone of both human skeletons, and the engine's fire and melee
// handlers work per equip index. Nothing in the base game puts a weapon there. This service does, beside the right
// hand's weapon, and keeps that weapon's 3D in step with the engine. What the hand may hold is each mod's own rule
// (Northern Fables: one-handed melee weapons and staves; B21_DualWield: pistols). The state lives in the DLL, so two
// mods that look after the same actor do not repair it twice.
#include <RE/Fallout.h>

#include <cstdint>
#include <optional>

namespace fusionframework::lefthand {
inline constexpr std::uint32_t kRightIndex = 0, kLeftIndex = 1;

// kGameDataReady or later. False when FO4's hand slots are missing; everything below then does nothing.
bool Available();
RE::BGSObjectInstance Equipped(RE::Actor& actor, std::uint32_t index);
// The left weapon's 3D is on the actor.
bool Has3D(RE::Actor& actor);
// The object's first stack that is not the right hand's only copy.
std::optional<std::uint32_t> FreeStack(RE::Actor& actor, const RE::TESBoundObject* object);
// Game thread. The right hand keeps its weapon. False when the left hand does not hold `object` afterwards.
bool Equip(RE::Actor& actor, RE::TESBoundObject* object, std::uint32_t stackID);
// Game thread. Empties equip index 1, weapon or shield. `takenOver`: another item gets the hand right after this call.
void Unequip(RE::Actor& actor, bool takenOver = false);
// Every frame while the left weapon shows, and once after a left equip that failed, from the actor's own update or the
// game thread: the left weapon hidden and shown with the right one (holstering, weapon switches), and the cull every
// equip puts on both weapons lifted once they are drawn.
void SyncCull(RE::Actor& actor);
// Game thread, every tick, for each actor whose left hand is the caller's business (its kind of item is or was in it;
// robots and turrets keep weapons of their own at index 1): SyncCull, 3D left behind by an unequip removed, 3D lost to
// a biped rebuild (any armor change) equipped again, and the stack flags an engine-side unequip leaves behind put right.
void Maintain(RE::Actor& actor);
// The equip index whose weapon is being fired on this thread. The engine only fires the right hand's (0); whoever fires
// the left hand's sets 1 around the call and 0 after it, so a fired-weapon listener can tell two like guns apart.
void SetFiringIndex(std::uint32_t index);
std::uint32_t FiringIndex();

// The player's left-hand key: one action for every mod. It empties the hand, or fills it with the first rule's pick.
struct Pick {
    RE::TESBoundObject* object{};
    std::uint32_t stackID{};
};
struct Rule {
    // What the player's left hand should take beside what the right hand holds now; no object = not this rule's case.
    Pick (*pick)(RE::Actor& player);
    // Optional, after the equip: what the engine only does for the right hand (charge, magazine).
    void (*equipped)(RE::Actor& player, const Pick& pick);
};
// kGameDataReady or later.
void AddRule(const Rule& rule);
// A keyboard key (virtual-key code) for Toggle while the game runs. Each mod names its configured key; the same key
// named twice is one key.
void AddKey(std::uint32_t virtualKey);
// Game thread.
void Toggle();
}
