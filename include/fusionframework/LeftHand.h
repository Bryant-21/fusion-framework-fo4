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
// Game thread. The engine took the left weapon out itself (a right weapon whose slot wants both hands) and the hand
// has been neither filled nor emptied (Unequip: the Pip-Boy toggle, the key) since: a mod that puts it back can tell
// that from the player emptying the hand while the game was paused in the Pip-Boy.
bool Displaced(RE::Actor& actor);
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

// AttackBlockHandler::HandleLeftAttackEvent, the aim / block button (a mouse's right button, a pad's left trigger).
// One detour in the DLL for every mod: the handlers run by ascending `order` (registration order within one) and the
// first that returns true has consumed the event, so the engine and the later handlers never see it; none does: the
// engine's. A handler may keep state from the events it passes on. Game thread. Call at plugin load or kGameDataReady;
// the hook installs with the first handler, so false means it failed and the handler will never run.
using AttackHandler = bool (*)(const RE::ButtonEvent* event);
bool AddAttackHandler(int order, AttackHandler handler);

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
// A keyboard key (virtual-key code) that designates the selected Pip-Boy row; it does nothing outside the Pip-Boy. Each mod names its configured key; the same key
// named twice is one key.
void AddKey(std::uint32_t virtualKey);
// Game thread. With the left hand empty it draws the offhand item; with nothing designated it says how to pick one.
void Toggle();

// The player's offhand item: one designation for every mod, any form a rule takes (a weapon, a shield, a Northern
// Fables spell). The Pip-Boy's Set Offhand hint (the left-hand key, L3 on a pad) and the favorites wheel's Left Hand
// set it and put it in the hand at once; Toggle (scripts, console) draws it or puts it away. Not saved: a new session starts with none.
struct OffhandRule {
    // The rule's mod can put `item` in the player's left hand.
    bool (*takes)(RE::Actor& player, const RE::TESForm* item);
    // Optional: puts `item` in the left hand its own way (Northern Fables' swords, shields, spells), replacing what the
    // hand holds, or empties a hand that holds it. Null: the Rule picks above equip it.
    void (*toggle)(RE::Actor& player, const RE::TESForm* item);
};
// kGameDataReady or later. Also registers the Pip-Boy hint and the favorites action with Fusion HUD once.
void AddOffhandRule(const OffhandRule& rule);
// Some rule takes `item`.
bool Takes(const RE::TESForm* item);
const RE::TESForm* Offhand();
// Game thread: `item` becomes the offhand item (with a notice) and goes in the left hand now; the offhand item the left
// hand holds is put away and the designation cleared instead (LeftHandRules.h PressClears).
void Designate(const RE::TESForm* item);
// The first left-hand key (virtual-key code), 0 none: for a mod's own hint that designates (a Pip-Boy tab of its own).
std::uint32_t Key();
}
