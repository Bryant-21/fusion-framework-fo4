#pragma once
// MenuControls::handlers: the game walks the array holding a pointer into it, so adding or removing a handler anywhere
// but at the top of that walk's own call can free the block under it (title-menu crash 2026-12-02, a kGameDataReady
// install on a loader thread). Never write the array or call MenuControls::RegisterHandler; these queue the change
// from any thread and FusionFramework.dll applies it just before the game's next walk.

#include <cstdint>

namespace RE {
class BSInputEventUser;
class ButtonEvent;
}

namespace fusionframework::input {
// Appended once, as MenuControls::RegisterHandler does.
void Register(RE::BSInputEventUser* user);
// First in the array (moved there when already in it), so it sees every button before the game's own handlers.
void RegisterFront(RE::BSInputEventUser* user);
void Unregister(RE::BSInputEventUser* user);

// The player's button handlers' OnButtonEvent (BSInputEventUser vtable slot 8), one detour per handler in the DLL for
// every mod. FusionFramework.dll writes the slot with the first handler or observer and calls whatever it held before.
enum class Button : std::uint32_t {
    kReadyWeapon,  // ReadyWeaponHandler: draw, holster, reload
    kAttackBlock,  // AttackBlockHandler: PrimaryAttack / SecondaryAttack, before it tells the hands apart
    kMeleeThrow,   // MeleeThrowHandler: bash, grenade throw
    kActivate,     // ActivateHandler
    kFavorites,    // FavoritesManager's input user: the quick keys and the favorites menu key
};
// `handler` is the engine's handler object (PlayerInputHandler, or FavoritesManager's BSInputEventUser). Handlers run
// by ascending `order` (registration order within one); the first that returns true has consumed the event and the
// engine and the later handlers never see it. A handler may change the event's `value`, `heldDownSecs` and
// `strUserEvent` for the handlers after it and the engine; FusionFramework puts all three back once the engine is done,
// so the game's next input handler gets the real event. Game thread. False when the hook failed (logged).
using ButtonHandler = bool (*)(void* handler, RE::ButtonEvent& event);
bool AddButtonHandler(Button button, std::int32_t order, ButtonHandler handler);
// After the handlers and the engine (whether or not a handler consumed the event), with the event put back.
using ButtonObserver = void (*)(void* handler, const RE::ButtonEvent& event);
bool AddButtonObserver(Button button, std::int32_t order, ButtonObserver observer);
}
