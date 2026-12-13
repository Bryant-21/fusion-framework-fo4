# Settings pages

Fusion Settings, in the pause menu, lists the settings of every mod in one window. There are three ways in, and a small file that
gives you a heading of your own.

## The ways in

- **An MCM page** (`Data/MCM/Config/<your mod>/config.json`). Nothing to change: players without MCM
  find it here, under MCM; for players with MCM it stays in MCM.
- **A plugin made for F4SE Menu Framework.** Nothing to change: players without F4SE Menu
  Framework find its pages here, under Script Extender; for players with it they stay in F4SE Menu Framework.
- **A page drawn with Fusion UI.** Set up the build as in [ui.md](ui.md), then register a client:

```cpp
fusionui::Register(page, {
    .name = "MyPlugin",
    .settings = true,
    .settingsLabel = "My Plugin",
    .settingsCategory = "Example Mods",
    .settingsVersion = "1.0.0",
});
```

`settingsCategory` is the heading the page goes under. Any text works, and pages with the same text share a heading. Draw a
page with `fusionui::modern::w`: `BeginRow`, `Switch`, `SliderFloat`, `EndRow`.

`settingsLabel`, `settingsCategory`, the `name` in a section file and the names of your links can be a `$Key` of your
translations, such as `"$MyPlugin_Section"`. They then show in the player's language. Use the same key everywhere the same
heading is meant. See [ui.md](ui.md) for the files.

## A heading of your own

Put a text file and a logo in `Data/F4SE/Plugins/FusionUI/Sections/`. This needs no plugin at all, so it works for a mod
that only has an MCM page.

`ExampleMods.toml`:

```toml
name = "Example Mods"
logo = "ExampleMods.png"
panels = ["MCM:ExampleQuest", "MenuFramework:Example Armory"]
```

- `name` is the heading. Fusion UI pages join it with the same text as their `settingsCategory`.
- `logo` is optional: a square image beside the file. 64 x 64 is enough.
- `panels` is optional: existing pages to move here. `MCM:` and the folder name in `Data/MCM/Config`, or `MenuFramework:`
  and the section name the plugin uses.

Call the file after yourself, so that it does not overwrite another author's. Several files with the same `name` add up, so
each of your mods can ship one.

The files are read once, when the game starts. A file with a mistake is skipped, and `FusionFramework.log` says why. These
names are taken: `"Bryant21"`, `B21`, `Fusion`, `Fusion Setup`, `Framework`, `BACUP`, `MCM`, `Script Extender` and `UI 21`.
Pages of our own mods cannot be moved.

## Your links

`fusionui/modern/Support.h` draws a page of link cards:

```cpp
static constexpr fusionui::modern::SupportLink kLinks[]{
    {fusionui::modern::icon::Patreon, "Patreon", "https://www.patreon.com/you", IM_COL32(0xF9, 0x68, 0x54, 0xFF)},
};
fusionui::modern::SupportPage(kLinks);
```

Call it from a page of yours. Without links it shows ours.
