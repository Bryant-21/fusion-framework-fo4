# Buttons on the hint bars

A hint bar is the row of keys at the bottom of a menu: `E) Use  R) Drop`. Your mod can add its own buttons to the ones
**Fusion HUD** draws.

This part needs Fusion HUD, not only Fusion Framework. Without it there is no button, and the rest of your plugin works as
before, so give the player another way in if the button is the only one.

[samples/ExtensionSample](../../samples/ExtensionSample) puts "Open Clock" on the Pip-Boy, which closes the Pip-Boy and opens a
window.

## A button on the Pip-Boy

**1. Get the header.** It is `fusionhud/Provider.h`. The SDK has it. With xmake, add its folder to your target:

```lua
add_includedirs("extern/fusion-framework-fo4/src/tes")
```

**2. Offer the button.** Fusion HUD asks for your buttons every frame the Pip-Boy is open, so you can leave one out or change
its label at any time.

```cpp
#include "fusionhud/Provider.h"

void AddPipboyButton()  // at kGameDataReady, once
{
    const auto* fusionHud = fusionhud::FindHost();
    if (!fusionHud) return;  // no Fusion HUD, or one older than the header
    FUSIONHUD_Provider provider{.size = sizeof(provider), .name = "MyPlugin"};
    provider.pipboyHotkeys = [](void*, FUSIONHUD_PipboyHotkeySink* sink) {
        const FUSIONHUD_PipboyHotkey button{
            .size = sizeof(button),
            .id = "open",
            .key = "O",
            .label = "Open My Window",
            .enabled = 1,
            .flags = FUSIONHUD_HOTKEY_KEYBOARD | FUSIONHUD_HOTKEY_PAD | FUSIONHUD_HOTKEY_AFTER_CLOSE,
            .keyboard = 'O',
        };
        sink->add(sink->host, &button);
    };
    provider.pipboyHotkey = [](void*, const char* id) { fusionui::Open(window); };
    fusionHud->registerProvider(&provider);
}
```

**3. Act on it.** `pipboyHotkey` gets the `id` of the button that was pressed or clicked. Both callbacks run on the game's UI
thread: change the game through `F4SE::GetTaskInterface()->AddTask`.

The flags:

- `KEYBOARD`: Fusion HUD reads `keyboard`, a Windows virtual key, on every page. `key` is the text on the keycap. It is not read
  while the player types in the item search, or while another menu is over the Pip-Boy.
- `PAD`: the button gets a controller button too. Fusion HUD picks one the page leaves free, mostly View and another button
  held together. Set `gamepad` to ask for a certain one, and add the flag `CHORD` to ask for it with View held.
- `AFTER_CLOSE`: the Pip-Boy closes first, and you are called when the game runs again. Use it to open a window of your own.
- `STAT`, instead of `KEYBOARD` and `PAD`: the button is only on the STAT page.

Choose a key that no page uses. The Pip-Boy itself takes E, W, A, S, D, R, T, C, Q, V, X, Z, the number keys, Tab, Enter and
the arrows, and our own mods use F, G, H, K, L and N in it. That leaves B, I, J, M, O, P, U and Y.

`KEYBOARD`, and `AFTER_CLOSE` away from the STAT page, need Fusion HUD 2.0. An older one draws the button but ignores the key,
and a click on an `AFTER_CLOSE` button does nothing outside STAT.

## A button in Inspect and at the workbenches

`inspectFrame` is asked every frame the Inspect screen or a workbench is open, with the item on screen. `inspectHint` gets the
`id` of the button that was pressed or clicked. Add both to the same `provider`:

```cpp
provider.inspectFrame = [](void*, const FUSIONHUD_InspectSubject* subject, FUSIONHUD_InspectFrame*, FUSIONHUD_InspectHintSink* sink) {
    const auto* item = static_cast<const RE::TESBoundObject*>(subject->object);
    if (!item || !item->Is(RE::ENUM_FORM_ID::kWEAP)) return;  // only for the items your button is about
    const FUSIONHUD_InspectHint button{
        .size = sizeof(button),
        .id = "polish",
        .key = "P",
        .gamepad = subject->workbench ? "Xenon_R1" : "Xenon_X",
        .label = "Polish",
        .enabled = 1,
        .workbench = 1,
        .keyboard = 'P',
    };
    sink->add(sink->host, &button);
};
provider.inspectHint = [](void*, const char* id) { Polish(); };
```

- `keyboard`: Fusion HUD reads this key and the controller button in `gamepad`, but not while the player types a search or a
  name, or while another window is open. Leave it 0 only if your plugin reads its own key. Never do both, or one press acts twice.
- `workbench`: 1 shows the button at the workbenches too. With 0 it is only in Inspect.
- `enabled`: 0 greys the button, and neither the key nor a click works.
- Free keys here: B, G, H, I, J, M, N, O, P, U and Y. On a controller, X in Inspect and RB (`Xenon_R1`) at the workbenches.

Fusion HUD reads the key from version 2.0 on. An older one still draws the button in Inspect and takes its clicks.

## When two mods want the same key

The screen's own keys always win. After them comes a mod that reads its key itself, because Fusion HUD cannot stop it, and then
the first mod in provider order (`priority`, then name). The other button stays on the bar, shows "Mouse 1" as its key, and
still answers a click. `FusionHUD.log` in `Documents\My Games\Fallout4\F4SE` names both mods and the key once:

```
hint keys: MyPlugin's "open" button does not get O, OtherMod uses it. A click on the button still works.
```

## The other bars

All of these are callbacks of the same `FUSIONHUD_Provider`:

- **Level-up perk chart:** `pipboyHotkeys` with the flag `FUSIONHUD_HOTKEY_PERKCHART`. Fusion HUD reads the key.
- **A Pip-Boy tab of your own:** `pipboyTabs` and `pipboyTab`, whose keys come back through `pipboyTabAction`.
- **Workshop build menu:** `workshopFrame`. Fusion HUD reads the key and calls `workshopAction`.
- **The prompt on what you look at** ("E) Open"): `rolloverHints`. It only draws; you read the key yourself.

`rolloverHints` came later than the header described above. For it, take `include/fusionhud` from the
[Fusion HUD repository](https://github.com/Bryant-21/fusion-hud-fo4). `FindHost()` then also asks for a Fusion HUD at least
that new.
