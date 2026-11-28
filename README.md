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
| `fusionframework/ActorUpdate.h` | `actors::OnUpdate` (per actor, per frame: RestoreHealth inside UpdateMagic), `actors::OnRestoreHealth`, `actors::OnUpdateMagic` (after every UpdateMagic), `actors::Install()` |
| `fusionframework/Busy.h` | `busy::Set/Clear/Active`: work that must finish before the player starts or loads a game (F4FS shader compile); menus wait while one is set |
| `fusionframework/Task.h` | `task::Every(interval, gate, tick)`: coalesced game-thread ticker |
| `fusionframework/SourceTemplates.h` | `forms::TemplateSource(actor, category)`: the NPC that owns a template category |
| `fusionframework/TalesMapContract.h` | Tales ↔ Full Screen Map message contract (`tales_map`) |
| `fusionframework/Translations.h` | loads `Data/F4SE/Plugins/<table>_<lang>.txt` into the Scaleform translator |
| `fusionframework/PluginCatalogRules.h`, `fusionframework/PluginCatalog.h` | per-plugin JSON catalogs, `F4SE/Plugins/<owner>/<feature>/<plugin>.json` |
| `fusionframework/PapyrusCompat.h` | safe `PackVariable`/`UnpackVariable` specializations; include it in every TU (pch) |
| `fusionframework/tes/ResourceAPI.h`, `fusionframework/tes/ProgressionAPI.h` | shared Elder Scrolls runtime: `tes::FindResources()` (export `FusionFramework_GetResourceAPI`) registers resource pools, spell bindings and cost callbacks (cast-phase consumption, regeneration with delay, the Fusion HUD magicka provider); `tes::FindProgression()` (export `FusionFramework_GetProgressionAPI`) runs a game's skill/level rules on detected uses (co-save record `TPRG`, Papyrus through Fusion Papyrus `Fusion:Skyrim.IncrementSkill`); one-handed weapon + converted shield selection from the `B21_TES_ShieldEquipment` / `B21_TES_WeaponShieldActive` keywords. Hooks go in only once a consumer registers or a plugin carries those keywords |
| `fusionframework/AnimationBridgeAPI.h` | the animation bridge: plays converted creatures from their source clips and springs beast tails; export `FusionFramework_GetAnimationBridgeAPI`; catalogs in `Data/F4SE/Plugins/FusionFramework/AnimationBridge/*.json`, idle without one ([docs/animation-bridge.md](docs/animation-bridge.md)) |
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
host always starts, since the framework's own Engine Fixes and New Game pages are clients. Shared widgets and screens draw in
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

Includes the following engine fixes (the Papyrus ones, buffered script reads and the overflow stack-dump limit, live
in Fusion Papyrus and its `FusionPapyrus.toml`). All are on by default; turn one off on the in-game Engine Fixes page (Fusion
settings) or with its key in `FusionFramework.toml`, then restart the game:

* AutoCalcHealth (`[Fixes] bAutoCalcHealth = true`) - The game stores an auto-calculated NPC's health in 16 bits, so an NPC above 32767 health spawns with a negative value, dead on arrival or unkillable; the fix restores the true health when the actor loads.
* BSFilePrefetchLifetime (`[Fixes] bBSFilePrefetchLifetime = true`) - A file or its page cache can be destroyed while its prefetch reads are still in flight; the fix waits for them first and skips prefetches that have no cache.
* CombatAttackLocationFix (`[Fixes] bCombatAttackLocation = true`) - The combat attack-location navmesh search keeps a stale pointer to an array it can grow, then reads freed memory; the fix reloads the pointer after each append.
* GrassShapeRace (`[Fixes] bGrassShapeRace = true`) - When the cell grid catches up several cells in one shift (a vehicle, a fast scripted move), an IO thread can still be adding grass to a shared grass shape that the main thread has just freed; the fix keeps the shape alive until that build finishes.
* InteriorCoordinateLimit (`[Fixes] bInteriorCoordinateLimit = true`) - Before an interior builds its physics world, the engine moves every placed object past ±30,000 units onto the arrival point; the fix lifts that limit so large interiors keep their layout.
* ObjectCloth (`[Fixes] bObjectCloth = true`) - The game runs cloth physics only on clothes an actor wears: a placed object with cloth (a flag, banner, curtain, furniture or a dropped weapon) crashes as its cell loads, and a weapon an actor holds keeps its cloth rigid. The fix gives that cloth the object's own model as its skeleton, so it simulates; cloth that would still have no skeleton stays rigid instead of crashing.
* PatrolStartAtNearest (`[Fixes] bPatrolStartAtNearest = true`) - A patrol set to "Start At Nearest" measures the actor's distance to its first point on every pass, so it always restarts there and walks back to the start of its route after every interruption; the fix picks the point nearest the actor (the vanilla Patrol template has it on by default).
* PrecombineIndex (`[Precombines] bOverflowIndex = true`) - The game keeps every plugin's precombine CDX rows in one three-level index, which a large exterior set overflows, a startup crash in CDX::Register; the fix loads each plugin's `<plugin> - Exterior.cdx` into an index of its own, and can do the same for any other `<plugin>.cdx` that would overflow. Experimental.
* ScaleformFastStrings (`[Fixes] bScaleformFastStrings = true`) - Scaleform walks UTF-8 for every length, charAt, substring and indexOf; the fix answers plain-ASCII strings directly and leaves every other input to the engine.
* ScaleformFirstInit (`[Fixes] bScaleformFirstInit = true`) - The first frame can start the Scaleform renderer with no render target bound when the loading-screen thread starts too late at launch, a null read that closes the game before the main menu; the fix binds the frame buffer for that call.
* StoryConditionScope (`[Fixes] bStoryConditionScope = true`) - Story Manager checks a quest's start conditions without the quest, so a condition on a quest alias reads the alias number as a pointer; the fix supplies the owning quest.
* StreamerAtomicSignal (`[Fixes] bStreamerAtomicSignal = true`) - The file streamer counts finished physical reads with a plain increment that concurrent reads can lose; the fix makes it atomic.
* StreamerColdListFix (`[Fixes] bStreamerColdListFix = true`) - The file streamer's eviction scan can loop forever on a null cursor, and removing the last hot entry revives it; the fix ends the scan and keeps the entry detached.
* StreamerTombstoneRebuild (`[Fixes] bStreamerTombstoneRebuild = true`) - Deleted entries pile up in the file streamer's page-cache table and slow every lookup; the fix rebuilds the table once a quarter of it is tombstones.

## License

Copyright (C) 2026 Bryant-21

Fusion Framework is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License as published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).

MinHook keeps its own license ([vendor/minhook/LICENSE.txt](vendor/minhook/LICENSE.txt)); bundled fonts
and the build dependencies keep theirs ([THIRD_PARTY.md](THIRD_PARTY.md)). How AI tools
were used: [AI_CONTRIBUTIONS.md](AI_CONTRIBUTIONS.md).
