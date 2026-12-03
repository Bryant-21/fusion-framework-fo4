#pragma once
// MenuControls::handlers: the game walks the array holding a pointer into it, so adding or removing a handler anywhere
// but at the top of that walk's own call can free the block under it (title-menu crash 2026-12-02, a kGameDataReady
// install on a loader thread). Never write the array or call MenuControls::RegisterHandler; these queue the change
// from any thread and FusionFramework.dll applies it just before the game's next walk.

namespace RE {
class BSInputEventUser;
}

namespace fusionframework::input {
// Appended once, as MenuControls::RegisterHandler does.
void Register(RE::BSInputEventUser* user);
// First in the array (moved there when already in it), so it sees every button before the game's own handlers.
void RegisterFront(RE::BSInputEventUser* user);
void Unregister(RE::BSInputEventUser* user);
}
