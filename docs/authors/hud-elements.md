# HUD elements

A HUD element is a piece of your own on the game's HUD: a clock, a speedometer, a meter. You draw it. Fusion Framework tells
you where, how large and in which colour, so that the player can arrange it together with the rest of the HUD.

The layout editor is part of **Fusion HUD**. There your element is listed, dragged, snapped, scaled, hidden, reset and saved
in presets like our own pieces. Without Fusion HUD there is no editor: your element draws at the place you gave it, or where
`Data/F4SE/Plugins/FusionUI/hud_layout.toml` says.

Set up the build as in [ui.md](ui.md). The API is `include/fusionui/HudElements.h`, plain C and commented in full.

## Add it once

```cpp
#include "fusionui/HudElements.h"

FUSIONUI_HudElementId speed;

void AddSpeedometer()  // after require::Check passed
{
    const FUSIONUI_HudElementDesc desc{
        .size = sizeof(desc),
        .id = "ExampleMod.speed",
        .label = "$ExampleMod_Speedometer",
        .box = {.anchor = FUSIONUI_HUD_ANCHOR_BOTTOM_RIGHT, .x = -60, .y = -230, .width = 240, .height = 70},
        .preview = [](void*, FUSIONUI_HudElementId id) { DrawSpeed(id, 42); },
    };
    speed = FUSIONUI_HudElements()->add(&desc);
}
```

- `id` is `<YourMod>.<element>`. The player's layout is saved under it, so never change it. An `id` that is already there is
  refused: `add` returns 0 and `FusionFramework.log` says why.
- `label` is the name in the editor. `$Key` is looked up in the game's translations.
- `box` is where it starts out. The screen is 1080 units high and, at 16:9, 1920 wide; `x` and `y` go right and down from
  the anchor. On wider screens it stays at its edge.
- `styleBoxes` is optional: another box for a HUD style where the first one would cover something.
- `preview` draws the element in the editor, with made-up values. Without it the editor shows a box with the label.

## Draw it every frame

In the `Draw` of an overlay client (`.modal = false`):

```cpp
void DrawSpeed(FUSIONUI_HudElementId id, int kmh)
{
    FUSIONUI_HudPlacement at{.size = sizeof(at)};
    if (!FUSIONUI_HudElements()->place(id, 0, 0, &at)) return;
    const auto text = std::format("{} km/h", kmh);
    ImGui::GetBackgroundDrawList()->AddText(ImGui::GetFont(), 44 * at.scale, {at.x, at.y}, at.color, text.c_str());
}
```

- `place` returns 0 when there is nothing to draw: the player hid the element, the game hides its HUD, or the editor is open.
  With the flag `FUSIONUI_HUD_ELEMENT_ALWAYS` it keeps answering while the game hides its HUD.
- `at.x` and `at.y` are the top left corner in pixels. Multiply your sizes by `at.scale` and draw in `at.color`, which is the
  player's HUD colour. Multiply `at.alpha` into any other colour.
- If the size changes while playing, pass the current one to `place` instead of the zeros, in the same units as the box. The
  anchored corner stays where it is.
- `at.style` is the HUD's look (`FUSIONUI_HUD_STYLE_*`), if you want to match it.

Something that follows a point in the world takes the flag `FUSIONUI_HUD_ELEMENT_SHOW_HIDE_ONLY`: the player can show or hide
it, and `place` gives only scale, colour and alpha.

## A move button for players without Fusion HUD

Players without Fusion HUD have no layout editor. Give them a button on your settings page:

```cpp
const auto* api = FUSIONUI_HudElements();
if (FUSIONUI_HUD_ELEMENTS_HAS(api, move) && w::Button("Move speedometer")) api->move(speed);
```

The settings page hides and the screen shows your `preview`. The player drags it, or moves it with the arrow keys, D-pad or
left stick, resizes it (0.1 to 2 times) with the mouse wheel, + and -, or LB and RB, then saves or cancels, and the settings
page comes back. The place and size are saved for the HUD style in use, as the
editor saves it. `move` returns 0 for an unknown id or one with `FUSIONUI_HUD_ELEMENT_SHOW_HIDE_ONLY`. An older Fusion
Framework has no `move`: `FUSIONUI_HUD_ELEMENTS_HAS` is then false, so hide the button.

## Good to know

- `add` and `remove` work from any thread, and at any time. An element added late shows up in the editor at once.
- `remove` keeps the player's saved place for next time. So does uninstalling your mod.
- A preview that throws is replaced by a box with the label and named in the log; the editor keeps working.
- A plugin that does not link `FusionFramework.lib` can look the function up instead: `GetProcAddress` for
  `FUSIONUI_HUD_ELEMENTS_EXPORT` in the loaded `FusionFramework.dll`, once F4SE sent `kPostLoad`. Null means the player has
  an older version.

## By hand

`hud_layout.toml` keeps one table per HUD style (`fo4`, `fo76`, `fo76minimal`, `pipboy3000` for Fallout 3 and New Vegas,
`skyrim`, `starfield`):

```toml
[fo4.ext.ExampleMod.speed]
visible = true
x = 40.0
y = -20.0
scale = 1.25
```

`x` and `y` are offsets from the place you gave it, `scale` is 0.1 to 2.
