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
bool Has3D(RE::Actor& actor);
// Game thread. True when the engine took the left weapon out itself (a right weapon whose slot wants both hands) and
// nothing has filled or emptied the hand since (Unequip: the Pip-Boy toggle, the key). A mod that puts the weapon back
// can tell this from the player emptying the hand while the game was paused in the Pip-Boy.
bool Displaced(RE::Actor& actor);
// The object's first stack that is not the right hand's only copy. For the player's offhand weapon it is the copy they
// picked (LeftHandRules.h OffhandStack), or nothing when that one is not free.
std::optional<std::uint32_t> FreeStack(RE::Actor& actor, const RE::TESBoundObject* object);
// Game thread. The right hand keeps its weapon. False when the left hand does not hold `object` afterwards.
bool Equip(RE::Actor& actor, RE::TESBoundObject* object, std::uint32_t stackID);
// Game thread. Empties equip index 1, weapon or shield. `takenOver` is true when another item gets the hand right
// after this call.
void Unequip(RE::Actor& actor, bool takenOver = false);
// Call every frame while the left weapon shows, and once after a left equip that failed, from the actor's own update or
// the game thread. It hides and shows the left weapon with the right one (holstering, weapon switches), and lifts the
// cull every equip puts on both weapons once they are drawn.
void SyncCull(RE::Actor& actor);
// Game thread, every tick, for each actor whose left hand is the caller's business (its kind of item is or was in it;
// robots and turrets keep weapons of their own at index 1). It runs SyncCull, removes 3D left behind by an unequip,
// equips again 3D lost to a biped rebuild (any armor change), and puts right the stack flags an engine-side unequip
// leaves behind.
void Maintain(RE::Actor& actor);
// The equip index whose weapon is being fired on this thread. The engine only fires the right hand's (0); whoever fires
// the left hand's sets 1 around the call and 0 after it, so a fired-weapon listener can tell two like guns apart.
void SetFiringIndex(std::uint32_t index);
std::uint32_t FiringIndex();

// AttackBlockHandler::HandleLeftAttackEvent, the aim / block button (a mouse's right button, a pad's left trigger).
// One detour in the DLL for every mod. Handlers run by ascending `order` (registration order within one). The first
// that returns true has consumed the event, so the engine and the later handlers never see it. If none does, the
// engine handles it. A handler may keep state from the events it passes on. Game thread. Call at plugin load or
// kGameDataReady. The hook installs with the first handler, so false means it failed and the handler will never run.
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
// A keyboard key (virtual-key code) that designates the selected Pip-Boy row. It does nothing outside the Pip-Boy.
// The key is the Keybindings page's "Set Offhand" hotkey (provider "FusionFramework", id "OffhandKey"): the first key a
// mod names at kGameDataReady is its default, and the player's choice there wins. Draw its editor with
// fusionui::keys::HotkeyEditor("FusionFramework", "OffhandKey").
void AddKey(std::uint32_t virtualKey);
// The controller button that does the same: a BS_BUTTON_CODE. It is the default of the "Set Offhand (controller)" hotkey
// (id "OffhandPad"), LB unless a mod names one at kGameDataReady; `view` makes it the chord View + button. On a lone LB,
// View stands in where the Pip-Boy page uses LB. In the Pip-Boy a chord holds View only. Any thread.
struct PadButton {
    std::uint32_t button{};
    bool view{};
};
void SetPadButton(PadButton button);
// The service's corner messages (the offhand picked or cleared, what went in the hand, why nothing did). On until a mod
// sets its player's choice; the log gets them either way. Any thread.
void SetNotices(bool on);
// Game thread. With the left hand empty it draws the offhand item; with nothing designated it says how to pick one.
void Toggle();

// The player's offhand item: one designation for every mod, any form a rule takes (a weapon, a shield, a Northern
// Fables spell). The Pip-Boy's Set Offhand hint (the left-hand key, or the pad button) and the favorites wheel's Left Hand
// set it and put it in the hand at once. Toggle (scripts, console) draws it or puts it away. Saved with the game; a
// load puts it back in the left hand if it was there.
struct OffhandRule {
    // The rule's mod can put `item` in the player's left hand.
    bool (*takes)(RE::Actor& player, const RE::TESForm* item);
    // Optional: puts `item` in the left hand its own way (Northern Fables' swords, shields, spells), replacing what the
    // hand holds, or empties a hand that holds it. Null: the Rule picks above equip it.
    void (*toggle)(RE::Actor& player, const RE::TESForm* item);
};
// kGameDataReady or later. Also sets up the Pip-Boy hint once: with Fusion HUD (and the favorites
// action), else on the game's own Pip-Boy.
void AddOffhandRule(const OffhandRule& rule);
bool Takes(const RE::TESForm* item);
const RE::TESForm* Offhand();
// Game thread. Makes `item` the offhand item, with a notice, and puts it in the left hand. If the left hand already
// holds the offhand item, it is put away and the designation cleared instead (LeftHandRules.h PressClears).
void Designate(const RE::TESForm* item);
// The first left-hand key (virtual-key code), 0 for none. For a mod's own hint that designates (a Pip-Boy tab of its
// own).
std::uint32_t Key();
}
