# Fusion Framework

![Fusion Framework logo](logo.png)

Fusion Framework, shared F4SE tooling for all Fusion family mods, shipped as one DLL
(`FusionFramework.dll`) with the Fusion UI host built in. Players install this one mod.

| Header | What |
|---|---|
| `fusionframework/FormLookup.h` | `forms::LoadedFile/LookupFormID/LookupForm<T>` against the compiled load order |
| `fusionframework/Log.h`, `fusionframework/Paths.h` | `log::Init(plugin)`, `paths::GameRoot()`, `paths::DataDir(plugin)` |
| `fusionframework/Config.h` | every plugin's TOML config (toml11): `config::Document` typed get/set that keeps comments, `config::Store` cached reads, atomic writes, shipped defaults |
| `fusionframework/PluginToml.h` | `config::LoadPluginToml(plugin)`: `Data/F4SE/Plugins/<plugin>.toml`, logged, defaults when missing |
| `fusionframework/Hooks.h` | `hooks::Install(hooks, feature)`: all-or-nothing MinHook install (REL::ID or VariantID) with rollback |
| `fusionframework/ActorUpdate.h` | `actors::OnUpdate` (per actor, per frame: RestoreHealth inside UpdateMagic), `actors::OnRestoreHealth`, `actors::Install()` |
| `fusionframework/Busy.h` | `busy::Set/Clear/Active`: work that must finish before the player starts or loads a game (F4FS shader compile); menus wait while one is set |
| `fusionframework/Task.h` | `task::Every(interval, gate, tick)`: coalesced game-thread ticker |
| `fusionframework/SourceTemplates.h` | `forms::TemplateSource(actor, category)`: the NPC that owns a template category |
| `fusionframework/TalesMapContract.h` | Tales ↔ Full Screen Map message contract (`tales_map`) |
| `fusionframework/Translations.h` | loads `Data/F4SE/Plugins/<table>_<lang>.txt` into the Scaleform translator |
| `fusionframework/PluginCatalogRules.h`, `fusionframework/PluginCatalog.h` | per-plugin JSON catalogs, `F4SE/Plugins/<owner>/<feature>/<plugin>.json` |
| `fusionframework/PapyrusCompat.h` | safe `PackVariable`/`UnpackVariable` specializations; include it in every TU (pch) |
| `fusion-framework-minhook` | MinHook static library target |

## Use

```lua
includes("../fusion-framework-fo4/xmake.lua")

target("MyPlugin")
    add_rules("commonlibf4.plugin", { ... })
    add_packages("spdlog", "nlohmann_json")
    fusionframework_use()            -- headers, sources, MinHook
    fusionui_use()                   -- Fusion UI headers (ImGui lives in FusionFramework.dll)

target("my_tool")
    fusionframework_use_config()     -- headers + config Document/Store, needs spdlog, no engine code

target("my_tests")
    fusionframework_use_pure()       -- headers + config Document only, no engine or Windows code
```

Config files are TOML. Keep every comment directly above the key or table header it describes:
saves keep those comments but drop blank lines and free-floating comments.

The consumer provides CommonLibF4, spdlog and nlohmann_json, and its pch must include
`fusionframework/PapyrusCompat.h` (after `RE/Fallout.h`): the framework compiles those Papyrus
specializations into the DLL, so every translation unit has to see them.

## Fusion UI

A shared Dear ImGui UI for Fallout 4 F4SE plugins, built into `FusionFramework.dll` (sources in
`ui/`, headers in `include/fusionui`). Every plugin draws as a **client** of the one host: all
windows share one cursor, one input owner and one look that follows the player's HUD colour. The
host stays dormant until a plugin registers a UI client. Shared widgets and screens draw in
**Modern, Fallout 4, Fallout 76, Skyrim, Starfield and Fallout 3 / New Vegas** styles, switched
live in **Quick settings → Appearance → Theme**.

All icons were remade to be faithful to their source games. No native assets are used; all are
traced or drawn by hand.

```
xmake f -m releasedbg -y
xmake build fusionui_tests && xmake run fusionui_tests
```

The tests cover input translation, focus, the deferred task queue, D3D11 state save/restore (on
WARP), DDS parsing, the gamepad keyboard and pointer, and the performance metric store, lows, pin
codec and capture writers.

## Fusion Fixes

Includes the following engine fixes:

* CombatAttackLocationFix - The combat attack-location navmesh search keeps a stale pointer to an array it can grow, then reads freed memory; the fix reloads the pointer after each append.
* InteriorCoordinateLimit - Before an interior builds its physics world, the engine moves every placed object past ±30,000 units onto the arrival point; the fix lifts that limit so large interiors keep their layout.
* StoryConditionScope - Story Manager checks a quest's start conditions without the quest, so a condition on a quest alias reads the alias number as a pointer; the fix supplies the owning quest.

## License

Copyright (C) 2026 Bryant-21

Fusion Framework is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License as published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).

MinHook keeps its own license ([vendor/minhook/LICENSE.txt](vendor/minhook/LICENSE.txt)); bundled fonts
and the build dependencies keep theirs ([THIRD_PARTY.md](THIRD_PARTY.md)). How AI tools
were used: [AI_CONTRIBUTIONS.md](AI_CONTRIBUTIONS.md).
