# Fusion Framework

![Fusion Framework logo](logo.png)

Fusion Framework, shared F4SE tooling for all Fusion family mods, shipped as one DLL
(`FusionFramework.dll`) with the Fusion UI host built in. Players install this one mod.

Version 4.0.0. Requires Fallout 4 Old Gen 1.10.163, Next Gen 1.10.984 or the latest Anniversary Edition (1.11.x); 1.10.980 is not supported. Plugins built for 1.x, 2.x and 3.x still load.

| Header | What |
|---|---|
| `fusionframework/FormLookup.h` | `forms::LoadedFile/LookupFormID/LookupForm<T>` against the compiled load order |
| `fusionframework/Log.h`, `fusionframework/Paths.h` | `log::Init(plugin)`, `paths::GameRoot()`, `paths::DataDir(plugin)` |
| `fusionframework/Config.h` | every plugin's TOML config (toml11): `config::Document` typed get/set that keeps comments, `config::Store` cached reads, atomic writes, shipped defaults |
| `fusionframework/PluginToml.h` | `config::LoadPluginToml(plugin)`: `Data/F4SE/Plugins/<plugin>.toml`, logged, defaults when missing |
| `fusionframework/Hooks.h` | `hooks::Install(hooks, feature)`: all-or-nothing MinHook install (REL::ID or VariantID) with rollback |
| `fusionframework/Damage.h` | ordered physical, typed and resistance callbacks; `damage::AddHealthModifier` replaces the Health input at the guarded hit-task call site (OG 1.10.163, AE 1.11.221 and 1.11.240; NG 1.10.984 only when its bytes match), with a borrowed source `HitData` for resolved damage fields |
| `fusionframework/ActorUpdate.h` | `actors::OnUpdate` (per actor, per frame: RestoreHealth inside UpdateMagic), `actors::OnRestoreHealth`, `actors::OnUpdateMagic` (after every UpdateMagic), `actors::AddBaseValueOverride(order, fn)` (answer `Actor::GetBaseActorValue`; the first override that returns true wins), `actors::NativeBaseValue`, `actors::AddStaggerFilter(order, fn)` (false keeps `Actor::Stagger` from running), `actors::BeforeAmmo` / `AfterAmmo(order, fn)` (around `Actor::UseAmmo`; before may change the shot count), `actors::Install()`. The DLL owns each detour once for every mod |
| `fusionframework/BoneTree.h` | `bonetree::BeforePass(order, fn)`, `bonetree::AfterPass(order, fn)`: around `BSFlattenedBoneTree`'s node passes (vtable slots 0x30..0x32), to pose bones over this frame's worlds; the DLL writes the slots once, with the first listener |
| `fusionframework/ActivateChoices.h` | `activatechoices::AddProvider(order, {offer, chosen})`: the R) choice beside the activate prompt (`ActivateChoiceListener` slots 1 and 3); the first provider by order with a label shows it. Quick trade is provider 0 |
| `fusionframework/CrosshairPick.h` | `crosshair::AddFilter(order, fn)`: answer for the reference under the crosshair (a wreck for its loot container); the DLL owns the two `FindReferenceFor3D` calls in `ViewCaster::UpdatePickRef` and chains a mod that hooked them earlier |
| `fusionframework/Projectiles.h` | `projectiles::AfterAim(order, fn)`: after `Projectile::SetOriginAndDirection` (the gun aim, every frame for a held flame or beam); each listener gets and returns the aim result and may change the launch data |
| `fusionframework/InputHandlers.h` | `input::Register` / `RegisterFront` / `Unregister` (safe MenuControls handlers); `input::AddButtonHandler(button, order, fn)` and `input::AddButtonObserver(button, order, fn)`: the player's ReadyWeapon, AttackBlock, MeleeThrow, Activate and Favorites button handlers (vtable slot 8), one detour each in the DLL; the first handler that returns true consumes the event, and the event's value, hold and name are put back after the engine |
| `fusionframework/Explosions.h` | `explosions::AddListener(order, fn)` (after SpawnExplosion), `explosions::BeforeInit3D(order, fn)`, `explosions::AfterInit3D(order, fn)` (around `Explosion::CheckInit3D`, which starts the sounds and shakes the camera): the DLL owns both detours |
| `fusionframework/PlayerUpdate.h` | `player::BeforeUpdate(order, fn)`, `player::OnUpdate(order, fn)`: before / after `PlayerCharacter::Update`; the DLL writes vtable slot 0xCF once, with the first listener, and chains what it held |
| `fusionframework/Busy.h` | `busy::Set/Clear/Active`: work that must finish before the player starts or loads a game (F4FS shader compile); menus wait while one is set |
| `fusionframework/Task.h` | `task::Every(interval, gate, tick)`: coalesced game-thread ticker |
| `fusionframework/SourceTemplates.h` | `forms::TemplateSource(actor, category)`: the NPC that owns a template category |
| `fusionframework/TalesMapContract.h` | Tales ↔ Full Screen Map message contract (`tales_map`) |
| `fusionframework/Translations.h` | loads `Data/F4SE/Plugins/<table>_<lang>.txt` into the Scaleform translator |
| `fusionframework/PluginCatalogRules.h`, `fusionframework/PluginCatalog.h` | per-plugin JSON catalogs, `F4SE/Plugins/<owner>/<feature>/<plugin>.json` |
| `fusionframework/PapyrusCompat.h` | safe `PackVariable`/`UnpackVariable` specializations; include it in every TU (pch) |
| `fusionframework/tes/ResourceAPI.h`, `fusionframework/tes/ProgressionAPI.h` | shared Elder Scrolls runtime: `tes::FindResources()` (export `FusionFramework_GetResourceAPI`) registers resource pools, spell bindings and cost callbacks (cast-phase consumption, regeneration with delay, the Fusion HUD magicka provider); `tes::FindProgression()` (export `FusionFramework_GetProgressionAPI`) runs a game's skill/level rules on detected uses (co-save record `TPRG`, Papyrus through Fusion Papyrus `Fusion:Skyrim.IncrementSkill`); one-handed weapon + converted shield selection from the `B21_TES_ShieldEquipment` / `B21_TES_WeaponShieldActive` keywords. Hooks go in only once a consumer registers or a plugin carries those keywords |
| `fusionframework/AnimationBridgeAPI.h` | the animation bridge: plays converted creatures from their source clips and springs beast tails; export `FusionFramework_GetAnimationBridgeAPI`; catalogs in `Data/F4SE/Plugins/FusionFramework/AnimationBridge/*.json`, idle without one |
| `fusionframework/ModelSwapRules.h` | model swaps: a skin OMOD replaces meshes of the weapon or armor it is attached to; catalogs in `Data/F4SE/Plugins/FusionFramework/ModelSwaps/<plugin>.json`, idle without one (see [Model swaps](#model-swaps)) |
| `fusionframework/ClipSwap.h` | clip twins: one character graph plays `<clip><suffix>.hkx` beside each clip that has one (B21_DualWield's `_l` / `_r` hand clips; see [Clip twins](#clip-twins)) |
| `fusionframework/LeftHand.h` | the left hand of human actors: equip / unequip / cull sync / repairs, the left-hand key and one offhand for every mod, and `lefthand::AddAttackHandler(order, handler)`: the one detour of the aim / block button (`HandleLeftAttackEvent`), whose handlers run by ascending order until one returns true, else the engine's (B21_NorthernFables' crossbow aim and melee dual wield at 0, B21_DualWield's left trigger at 100) |
| `fusionframework/Components.h` | workbench components for any mod: `components::QuoteCosts(menu, costs)` (have / need per component, junk and linked workshops included, affordable or not) and `Spend(menu, costs, write)` (takes them, gives them back when your own write fails) ([docs/components.md](docs/components.md)) |
| `fusionframework/Payment.h` | prices based on the item, header-only: `payment::AttachmentMaterials(omods)` (what the mods on an item cost to craft) and `PayCaps(amount, write)` (takes caps, gives them back when your own write fails) |
| `fusionframework/Condition.h`, `ConditionRules.h` | equipment condition engine, so you can write your own condition mod: `condition::SetRules(rules)` (weapon / armor / power armor loss, NPC starting condition, the health the damage and armor formulas see), `SelectEquipment` / `RefreshSelection` / `WriteCondition` / `UnequipBroken` / `Revision`, `AddEquipBlocker`, `AddArmorRatingModifier`, `AddListeners`; the DLL owns the equip, combat, power armor and attack hooks and hooks nothing until something registers ([docs/condition.md](docs/condition.md)) |
| `fusionframework/ContainerNetworks.h`, `ContainerNetworkRules.h` | linked containers that share one inventory, so you can build your own stash: `networks::Add(network)` (home reference, members by base form or keyword, filter, weight limit, workbench source), `Home`, `NetworkOf`, `Sync`, `Full` ([docs/container-networks.md](docs/container-networks.md)) |
| `fusionframework/RepairKits.h` | the repair kits every condition mod shares: `condition::AddRepairKit(item, 1.0F / 1.5F)`, `condition::RepairKits()`; add kits without code in `Data/F4SE/Plugins/FusionFramework/RepairKits/<plugin>.json`; hooks nothing ([docs/condition.md](docs/condition.md#repair-kits)) |
| `fusionframework/StackExtra.h` | save an item stack's extra data (attached mods incl. legendary effects, custom name, condition) as bytes and put it back on another stack: `stackextra::EncodeLive(list, ModKeys::kPlugin)` for storage that survives load-order changes, `ModKeys::kRuntime` for an in-session stack identity, `Encode` / `Decode`, `Apply`, `RebuildInstanceData`, `Dependencies` |
| `fusion-framework-minhook` | MinHook static library target |

## For mod authors

- [Draw with Fusion UI](docs/authors/ui.md): get the headers with xmake or CMake, and your first window.
- [Settings pages](docs/authors/settings.md): your page in Fusion Settings, under a heading and logo of your own. MCM pages
  can have one without any code.
- [HUD elements](docs/authors/hud-elements.md): pieces of the HUD the player can move, resize and hide in Fusion HUD's layout
  editor.
- [Buttons on the hint bars](docs/authors/hint-bars.md): a button on the Pip-Boy and on Fusion HUD's other bars.

[samples/ExtensionSample](samples/ExtensionSample) does all of it in one small plugin.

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

## Model swaps

A skin mod (an OMOD) can replace any mesh of the weapon or armor it is attached to, on the actor, in the workbench,
the inventory preview and on the ground. No hooks are installed until a catalog names a loaded plugin and one of its
skins is a loaded OMOD, or while players turn it off (`[ModelSwaps] bEnabled`).

Ship one catalog per plugin at `Data/F4SE/Plugins/FusionFramework/ModelSwaps/<plugin file>.json` (e.g. `MyMod.esp.json`):

```json
{
  "version": 1,
  "skins": [
    {
      "form": "MyMod.esp:000F99",
      "editor_id": "mod_MyRifle_Skin_Gold",
      "models": [
        ["Weapons\MyRifle\Receiver.nif", "Weapons\MyRifle\Gold\Receiver.nif"],
        ["Weapons\MyRifle\MyRifle_go.nif", "Weapons\MyRifle\Gold\MyRifle_go.nif"]
      ]
    }
  ]
}
```

- `form` is the skin OMOD (`Plugin:ObjectID`, the load-order index left out); `editor_id` is only for people reading
  the file.
- `models` pairs each original mesh with its replacement. Paths are relative to `Meshes\` (a leading `Meshes\` is
  dropped), and case and slash direction don't matter. A pair whose two paths are the same is ignored.
- Catalogs merge in load order: a later plugin's row for the same `form` replaces the earlier one, and
  `"remove": true` drops it.
- One skin applies at a time: when several catalogued skins are attached, the first one wins.
- After a save loads, the player's 3D is rebuilt once if worn armor carries a catalogued skin, so a swapped worn
  model doesn't come back half-built.

## Clip twins

`fusionframework::clipswap` (`ClipSwap.h`, since 1.1.0) lets one character graph play a twin of a clip while other
graphs of the same behavior keep the original. A mod registers a graph (`BSAnimationGraphManager::graph[i]`) with a
suffix; every clip of that graph whose file has a twin then plays the twin.

- Lookup: for a clip `wpnreload.hkx` the twin is `wpnreload<suffix>.hkx` in the folder the game loads the original
  from (the first of the subgraph's animation folders that has the clip). Loose files and BA2s both work.
- When: at the clip's next start, never mid-clip. The twin's own length and annotations (as events) are used.
- Required events: `Set(graph, suffix, required)` skips a twin missing one of the `required` events its original
  has (event name before any `.`), logged once in `FusionFramework.log`.
- A name whose twin is itself a clip of the same subgraph (`walk_to_stand` + `_r`) is no twin.
- API: `Set(graph, suffix, required)` (empty suffix ends it; call before the graph goes), `Twins(graph)` (stems with
  a twin ready), `Playing(graph)` (clips playing: stem, twin or not, local time, length),
  `SetLocalTime(generator, seconds)` (lock one clip's time to another). Game thread only.

## Fusion UI

A shared Dear ImGui UI for Fallout 4 F4SE plugins, built into `FusionFramework.dll` (sources in
`ui/`, headers in `include/fusionui`). Every plugin draws as a **client** of the one host: all
windows share one cursor, one input owner and one look that follows the player's HUD colour. The
host always starts, since the framework's own Engine Fixes, Features and New Game pages are clients. Shared widgets and screens draw in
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

## Features

All are on by default except the other-game archives, the shared stash, power armor storage, swapped mouse buttons, the height and border limits switches and the reputation hostility. Each has a key in `FusionFramework.toml` and a control in Fusion
settings, on the Features page unless another page is named. Each entry says whether a change needs a restart.

* AlternateStart (`[AlternateStart] sStart = "vanilla"`, New Game page when a converted game is installed) - Picks the new-game start for the whole load order: Fallout 4's prewar intro and Vault 111, or an installed converted game's own start (Vault 76, the Mojave, the Capital Wasteland, Skyrim, Cyrodiil). No restart needed: applies to the next new game; existing saves keep their start.
* AnimationBridge (`[AnimationBridge] bTailRestPoseOnly = false`) - Diagnostic. Converted beast tails hold their authored rest pose instead of springing, which tells a rest-pose error from a spring error. Applies when a tail is found.
* BattleMusic (`[BattleMusic] bEnabled = true`) - Converted worlds play their own combat, death and dungeon cleared music; the Commonwealth keeps Fallout 4's. Works for any mod that ships a battle music catalog. Restart required.
* Bows (`[Bows] bEnabled = true`, `bStagger = true`) - Bows and crossbows of converted Elder Scrolls games fire when the arrow is released and use their own arrows and bolts; `bStagger` adds Skyrim's stagger to bow hits. Restart required.
* HandCasting (`[HandCasting] bEnabled = true`) - Spells, staffs and enchantments of converted Elder Scrolls games cast from the hands, left-hand spells included, with the item's charge kept on the item. Restart required.
* LoadScreens (`[LoadScreens] bEnabled = true`) - Loads into a converted world show that world's loading screens, and its screens never show in the Commonwealth. Works for any mod that ships a load screen catalog. Restart required.
* Localization (`[Localization] sLanguage = "auto"`) - The language of every Fusion window and of each mod's translation tables. `auto` follows Fallout 4's language; or `en`, `de`, `fr`, `it`, `es`, `esmx`, `pl`, `ptbr`, `ru`, `ja`, `cn` or `zhhans`, which needs a `FusionFramework_<code>.txt`. The language picker in Fusion Settings quick settings switches it at once and saves it here.
* ModelSwaps (`[ModelSwaps] bEnabled = true`) - A skin mod replaces the meshes of the weapon or armor it is attached to: worn, in the workbench, in the inventory preview and on the ground (see [Model swaps](#model-swaps)). Restart required.
* OtherGameArchives (`[Archives] bStarfieldArchives = false`, `bSkyrimArchives = false`) - Loads Starfield BA2 and Skyrim Special Edition BSA archives like Fallout 4's own. Off by default. Restart required.
* Origins (`[Origins] bRacialAbilities = false`, Features page) - Converted games' races can be picked in Fusion HUD's appearance menu at character creation (Race) while the character stays Fallout 4's human. Fusion Framework adds two of its own, Gen 1 synth and Gen 2 synth (body, head and first-person arms), as soon as `FusionFramework.esl` is enabled; there is no switch for them. With `bRacialAbilities` on, a picked race also gives its abilities. Acts at once.
* PerkSystems (`[PerkSystem] fo76 = "own"`, `legends = "beside"`, `skyrim = "own"`, Perk Systems page when a mod adds a system) - A converted game's own progression (FO76 perk cards, FNV/FO3 skills, perks and traits, Skyrim skills and perks) replaces Fallout 4's perk chart, runs beside it, or is left out (`fo4`). Restart required.
* PowerArmor (`[PowerArmor] sChassisStorage = "auto"`, `bRecallFrames = false`, `iTrackedFrames = 5`, Power Armor page) - COLLECT turns a power armor frame you have used into a chassis item; dropping the chassis places the frame again. `bRecallFrames` brings a frame you leave back to your inventory after 60 seconds, watching your `iTrackedFrames` (1-20) most recent frames. Off by default (see [Stash and power armor](#stash-and-power-armor)). Needs `FusionFramework.esl`. Applies when the pause menu closes.
* QuickTrade (`[QuickTrade] bEnabled = true`) - FO76's quick trade: looking at a vendor shows a second prompt, R) Trade (X on a controller), that opens barter without the dialogue. Restart required.
* Reputation (`[Reputation] bKarma = true`, `bReputation = true`, `bHostility = false`, `fScale = 1.0`) - Karma and faction reputation for converted games. Nothing runs until a mod's catalog or a mod registers a faction. `bKarma` and `bReputation` turn the catalog sources on or off, `bHostility` turns a faction hostile to you below its threshold, `fScale` (0.1 to 5) multiplies every catalog amount.
* SharedStash (`[Stash] sSharedStash = "auto"`, `bStashWeightLimit = true`, `iStashWeightLimit = 100`, Stash page) - Stash boxes share one inventory, and every crafting bench uses it; the weight limit (100, 400, 800 or 1200 lb) hands back deposits over it. Off by default (see [Stash and power armor](#stash-and-power-armor)). Needs `FusionFramework.esl` or a catalog that names the home. `sSharedStash` needs a restart; the limit applies at once.
* SwapMouseButtons (`[Controls] bSwapMouseButtons = false`) - Which mouse button each hand takes: off, the left button is the left hand and the right button the right hand; on, Fallout 4's own order, the right hand on the left button. One switch for a spell in each hand and for B21_DualWield's two weapons or a spell beside a weapon; controller triggers never change. Acts at once.
* WorldLimits (`[WorldLimits] bDisableHeightLimits = false`, `bDisableBorders = false`, Features page) - Disable Height Limits lets you, vehicles and loose objects stay higher than 200 m over the loaded land outdoors instead of being sent back down; Disable Borders lets you go past a world's border regions. Off by default. Acts at once.
* TalkDistance (`[Companions] fTalkDistance = 0.0`, Features page) - How far away a companion or follower still shows their Talk prompt when you point near them, in game units (150 to 4000 on the page, shown in metres). The game itself has no limit there: the prompt reaches as far as aim assist does. Command mode keeps the game's reach, so you can still send them far away. `0` leaves the game's own. Acts at once.

## Stash and power armor

Two features moved in from B21_Stash and B21_PowerArmor. Their records live in `FusionFramework.esl` (light, needs only
`Fallout4.esm`): turn that plugin on. Without it every other service runs, and these two stay off and say why in
`FusionFramework.log` and on their settings pages.

**Shared stash.** Every stash box you build (and every catalogued stash box in the world) shows one inventory, and every
crafting bench uses it after what you carry. Items keep their mods, legendary effects, names and condition. Catalogs
add boxes, and give the scrapbox (junk only) and ammo box (ammo only) networks a home: `Data/F4SE/Plugins/FusionFramework/Stash/<plugin>.json`,
read in load order (Fusion Framework ships `Fallout4.esm.json`; Tales from Appalachia names its
C.A.M.P. as the home). Mods reach it through `fusionframework/contracts/B21Stash.h` and Fusion Papyrus's `Stash`
provider, unchanged.

**Power armor.** Frames you have used get COLLECT beside ENTER and TRANSFER: the frame becomes a chassis item, and dropping
the chassis places the frame again, workshop style. Optional recall brings a frame you left back after 60 seconds.
Fusion Papyrus's `PowerArmor` provider (`Fusion:FO76.CollectPowerArmor`) and the Fusion HUD placement prompts work as
before.

Both are off by default (`"auto"`) and on when Tales from Appalachia is installed: a stash catalog with
`"turnOnStorage": true` turns them on. `"on"` and `"off"` always win. If B21_Stash.dll or B21_PowerArmor.dll is still installed, it keeps running its own
feature and Fusion Framework's copy stays off, so nothing runs twice.

## Fusion Fixes

Includes the following engine fixes (the Papyrus ones, buffered script reads and the overflow stack-dump limit, live
in Fusion Papyrus and its `FusionPapyrus.toml`). All are on by default; turn one off on the in-game Engine Fixes page (Fusion
settings) or with its key in `FusionFramework.toml`, then restart the game:

* AutoCalcHealth (`[Fixes] bAutoCalcHealth = true`) - The game stores an auto-calculated NPC's health in 16 bits, so an NPC above 32767 health spawns with a negative value, dead on arrival or unkillable; the fix restores the true health when the actor loads.
* BSFilePrefetchLifetime (`[Fixes] bBSFilePrefetchLifetime = false`) - A file or its page cache can be destroyed while its prefetch reads are still in flight; the fix waits for them first and skips prefetches that have no cache.
* ClosestLocAlias (`[Fixes] bClosestLocAlias = false`) - A quest location alias filled "closest to" another location alias reads that alias's location without checking it, so an empty one (the player's current location in a cell with none, as Sim Settlements 2's map-marker quest fills it) crashes TESQuest::FindLocForAlias; the fix fills the alias without the closest-to ordering. Experimental.
* ClothOffScreen (`[Fixes] bClothOffScreen = true`) - The game stops an NPC's cloth while the NPC is out of view and restarts it from its rest pose when the NPC is seen again, so a coat or backpack flair snaps straight when you look back; the fix keeps cloth within the game's full-simulation radius (about 2,200 units) running out of view, under the game's own cloth budget.
* CollisionMarkerOverlap (`[Fixes] bCollisionMarkerOverlap = true`) - An actor that loads inside a collision marker stays where it was placed instead of being pushed out (Fallout 76 turrets and bosses); the marker still blocks everyone else.
* CombatAttackLocationFix (`[Fixes] bCombatAttackLocation = true`) - The combat attack-location navmesh search keeps a stale pointer to an array it can grow, then reads freed memory; the fix reloads the pointer after each append.
* ContactSearch (`[Fixes] bContactSearch = false`) - On 1.11 the physics engine can search forever for the fourth of three contact points between two touching objects, and the game freezes; the fix makes it choose its points anew instead. Rare without mods that leave many small loose objects about; such a mod turns it on by itself (`fusionframework/EngineFixes.h`), and B21_DestructibleWorld does.
* DialogueConditionScope (`[Fixes] bDialogueConditionScope = true`) - With XDI installed, XDI evaluates dialogue lines itself and leaves out the quest the game's own check passes, so conditions on quest aliases (GetIsAliasRef, run on an alias) fail and choices or replies vanish; the fix supplies the line's quest. Affects every plugin's dialogue: Fallout 4 and its DLCs, and converted Fallout 76, Skyrim and Starfield dialogue.
* Directional loading priority (`[Fixes] devDirectionalLoadingPriority = false`) - When enabled, the game gives the scenery ahead of you higher priority as you move quickly outdoors. Critical objects still load first.
* Predictive cell loading (`[Fixes] devPredictiveCellLoading = false`) - When enabled, the game can read cell data early as you approach a new area. This leaves the size of the loaded area unchanged. Both options are off by default in Engine Fixes under World streaming and take effect after a restart.
* World streaming switches (`[Fixes] devResourceWorkerWake`, `devDeferGeometryRetries`, `devAdaptiveReferenceBudget`, `devPredictiveGeometryLoading`, `devResourceBatch`, `devShapeBatch`, all `false`) - Off by default, with the two above under World streaming in Engine Fixes: wake the graphics worker when a frame ends, give other work a turn while combined scenery waits for graphics buffers, adjust the time spent finishing queued references to recent frame times at 60 FPS, request combined scenery and visibility data one cell ahead, group graphics resource notifications, and let scenery workers prepare a second shape while the first waits. Restart required.
* GrassShapeRace (`[Fixes] bGrassShapeRace = true`) - When the cell grid catches up several cells in one shift (a vehicle, a fast scripted move), an IO thread can still be adding grass to a shared grass shape that the main thread has just freed; the fix keeps the shape alive until that build finishes. It also keeps two threads from growing a cell's list of grass groups at the same time, which could damage memory.
* HavokWorkers (`[Physics] iHavokWorkers = 0`) - Physics, animation and cloth share 4 job threads although the engine is built for 6; 5 or 6 raises that, never onto the last two cores. No measured gain so far; the game alone runs fine with its 4.
* InputDeviceSwitch (`[Fixes] bInputDeviceSwitch = true`) - The game ignores the keyboard and mouse as soon as a controller connects, so turning one on mid-game looks like a freeze; the fix follows the device in use and switches button prompts with it. Stands down when Addictol (turn on its `bInputSwitch` instead) or WattzIO - Input Swapper is loaded.
* InteriorCoordinateLimit (`[Fixes] bInteriorCoordinateLimit = true`) - Before an interior builds its physics world, the engine moves every placed object past ±30,000 units onto the arrival point; the fix lifts that limit so large interiors keep their layout.
* JointAngleWrap (`[Fixes] bJointAngleWrap = true`) - On 1.11 the physics engine wraps each joint angle of a ragdoll, hinge or motor into one turn in a loop that never ends once the angle is infinite or NaN, as after a physics blow-up, and the game freezes; the fix sets that angle to 0 and lets the loop end. 1.10.163 leaves the loop by itself.
* WetnessMaterialFlag (`[Fixes] bWetnessMaterialFlag = true`) - A material file with wetness screen space reflections on and environment mapping off (some Fallout: London signs) makes the game set a flag past the end of the material, in whatever memory comes next; with Addictol's memory manager that is the next material, and the game crashes when it uses or frees it. The fix sets the flag only on environment map materials.
* SpellPreload (`[Fixes] bSpellPreload = true`) - When an actor readies a spell, the game loads its models ahead of time. For a spell with a projectile, the load task lets go of itself while it is still being set up if the projectile's textures are already loaded or it has none, and the game crashes in QueuedFile::QueueMe. Fallout 4 has almost no such spells, converted Skyrim has hundreds. The fix keeps the task until it is queued.
* EnglishText (`[Fixes] bEnglishText = true`) - The game's menus read text as UTF-8, but some English text was saved as Windows-1252: a few lines of Fallout 4 itself and much of Fallout: London. Curly quotes, dashes and accented letters then show as broken characters and can swallow the letters after them. The fix converts such text as the game reads it; text that is already UTF-8 is never changed (moved from London Immigration).
* StoreHudColors (no setting) - On 1.11 the game turns the HUD color and both workbench colors white while the Creations menu is open. Quitting from there saved the white, so the colors stayed white for good; the fix keeps the player's own colors in the settings file and puts exactly those back as the menu closes.
* MusicContinuity (`[Fixes] bMusicContinuity = true`) - On each cell change the game looks the cell's music up a second time without a lock, often gets no music or the previous region's, and restarts the track, so the music starts over at most cell changes even inside one music region; the fix decides from one lookup and keeps the track playing while the new cell uses the same music. A cell with other music or none switches as before.
* ObjectCloth (`[Fixes] bObjectCloth = true`) - The game runs cloth physics only on clothes an actor wears: a placed object with cloth (a flag, banner, curtain, furniture or a dropped weapon) crashes as its cell loads, a weapon an actor holds keeps its cloth rigid, and so does an armor mod's model attached at a connect point (a backpack flair on a chain). The fix gives placed cloth the object's own model as its skeleton and attached cloth the actor's, so it simulates; cloth that would still have no skeleton stays rigid instead of crashing.
* OverloadedLand (`[Fixes] bOverloadedLand = true`) - The game draws a base and three more ground textures per quarter cell but counts the weight of every one, so ground a mod painted with more, or with a texture that has no texture set, turns black where those dominate; the fix keeps the three heaviest and spreads the rest over them and the base. Grass and footsteps still see every layer.
* PatrolStartAtNearest (`[Fixes] bPatrolStartAtNearest = true`) - A patrol set to "Start At Nearest" measures the actor's distance to its first point on every pass, so it always restarts there and walks back to the start of its route after every interruption; the fix picks the point nearest the actor (the vanilla Patrol template has it on by default).
* PrecombineObjectTables (`[Precombines] bDevObjectTables = false`) - Test switch: rotation matching, packed object tables and GPU restoration for hidden objects. Restart required.
* PrecombineIndex (`[Precombines] bOverflowIndex = true`) - The game keeps every plugin's precombine CDX rows in one three-level index, which a large exterior set overflows, a startup crash in CDX::Register; the fix loads each plugin's `<plugin> - Exterior.cdx` into an index of its own, and can do the same for any other `<plugin>.cdx` that would overflow. Experimental.
* ScaleformFastStrings (`[Fixes] bScaleformFastStrings = false`) - Scaleform walks UTF-8 for every length, charAt, substring and indexOf; the fix answers plain-ASCII strings directly and leaves every other input to the engine.
* ScaleformFirstInit (`[Fixes] bScaleformFirstInit = true`) - The first frame can start the Scaleform renderer with no render target bound when the loading-screen thread starts too late at launch, a null read that closes the game before the main menu; the fix binds the frame buffer for that call.
* MenuWaitsForRenderer (`[Fixes] bMenuWaitsForRenderer = true`) - With the intro skipped, the main menu can open on the first frame, before the Scaleform image loader exists, and its DLC banners crash the game (`BSScaleformImageLoader::AddTexture`); the fix keeps menus queued until the loader exists.
* ScaleformHeap (`[Fixes] bScaleformHeap = true`) - Fallout 4 1.10.163 only: Scaleform keeps menu memory in 128 MB segments, and a wrong comparison misses that a segment is full, so with many menu mods the game crashes in `Scaleform::HeapPT::BitSet1::SetUsed` instead of reserving the next segment; the fix corrects the comparison, as 1.10.984 and later have it.
* StoryConditionScope (`[Fixes] bStoryConditionScope = true`) - Story Manager checks a quest's start conditions without the quest, so a condition on a quest alias reads the alias number as a pointer; the fix supplies the owning quest.
* StreamerAtomicSignal (`[Fixes] bStreamerAtomicSignal = false`) - The file streamer counts finished physical reads with a plain increment that concurrent reads can lose; the fix makes it atomic.
* StreamerColdListFix (`[Fixes] bStreamerColdListFix = false`) - The file streamer's eviction scan can loop forever on a null cursor, and removing the last hot entry revives it; the fix ends the scan and keeps the entry detached.
* StreamerTombstoneRebuild (`[Fixes] bStreamerTombstoneRebuild = false`) - Deleted entries pile up in the file streamer's page-cache table and slow every lookup; the fix rebuilds the table once a quarter of it is tombstones.
* StuckLOD (`[Fixes] bStuckLOD = true`) - A loaded cell hides its distant objects only once a count of queued ones reaches zero, and the game can leave that count above zero, so the rough distant version stays over the real one until the next loading screen; the fix gives a cell that has waited 10 seconds the reset a loading screen gives every cell.

## FusionUI.toml

Keys are not set here: every key of every Fusion mod, keyboard and controller (controller chords such as View + A too), is rebound on Fusion Settings > Keybindings and saved in this file.

The settings every Fusion window shares: the game style, window looks, controller pointer and the performance overlay.
It lives in `Data/F4SE/Plugins/FusionUI.toml` and is created on first change. Fusion Settings (Quick settings) writes it;
you can also edit it by hand. The style is re-read about once a second, so it applies live. The controller keys are read
once at start, so restart the game after editing them.

* Style (`[Style] sStyle = "auto"`, `bStyleFollowsPipboy = true`, `sColorScheme = "hud"`, `sHighlightColor = "auto"`) - The game style every Fusion window draws in (the HUD, the map, gameplay menus). `sStyle` is `auto`, `fo76`, `fo76minimal`, `fo4`, `london`, `fnv`, `fo3`, `skyrim` or `starfield`; `auto` follows the world you are in. `bStyleFollowsPipboy` makes the style follow the Pip-Boy you hold. `sColorScheme` is `hud`, `dark`, `fo76`, `starfield` or `custom` (your own colors, see below). `sHighlightColor` is `auto` or a colour as `RRGGBB`.
* Cursor size (`[Style] fCursorScale = 1.0`) - The size of the mouse and controller cursor in every Fusion window (the HUD, the map, menus, tools and Fusion Settings), on top of the interface scale. 0.5 to 3.0. Applies at once from Fusion Settings → Style; a hand edit applies when a Fusion window next gains focus. Menus Fallout 4 draws itself keep the game's cursor.
* Custom colors (`[CustomColors] sMain`, `sHighlight`, `sBackground`, `sHealth`, `sAP`, `sRads`, `sEnemy`, `sFriendly`, `sWarning`) - The colors of the Custom color scheme, each `RRGGBB` (`sBackground` takes `RRGGBBAA` for its opacity). A missing one is Automatic. A picked color wins over the colorblind palette, the highlight color and the background color; a team, Quick-Boy or map color you set yourself stays. Saved schemes are files in `Data/F4SE/Plugins/FusionUI/ColorSchemes/`: copy one out to share it, drop one in to use it.
* Modern (`[Modern] BackgroundOpacity = 0.90`, `TextScale = 1.0`, `TableTextSize = 14.0`, `BackgroundColor = "default"`, `Theme = "modern"`, `Cursor = "theme"`, `IconSet = "theme"`, `Crosshair = "theme"`) - The look of Fusion's windows. `BackgroundOpacity` is 0.3 to 1.0. `TextScale` is 0.7 to 1.6. `TableTextSize` is 10 to 22. `BackgroundColor` is `default` or `#RRGGBB` and replaces every window background. `Theme` is `modern`, `fo4`, `fo76`, `skyrim`, `starfield` or `fnv`. `Cursor` and `IconSet` are `theme`, `default` or a style name (`fo4`, `fo76`, `skyrim`, `starfield`, `fnv`); `Cursor` also takes `simple`. `Crosshair` is `theme`, `none` or a crosshair key. A `[Modern.<window>]` table, for example `[Modern.FUSIONUI_Settings]`, holds the same keys for one window and wins over `[Modern]`; the Fusion Settings window follows the HUD style until it has its own `Theme`.
* Windows (`[Windows] <Window>Fullscreen`, `<Window>ExpandModSettings`, and one key per saved panel state) - Remembered window state, written by the windows themselves. You do not need to edit it.
* Button prompts (`[Gamepad] sButtonPrompts = "auto"`) - Whose buttons every Fusion menu and hint shows. `auto` follows the device you used last, or what WattzIO - Input Swapper or Addictol picks while one of them is loaded; `controller` or `keyboard` always shows that one, which keeps the prompts steady when you play with both at once. Your controller, keyboard and mouse all keep working whatever is shown. Menus Fallout 4 draws itself are not changed. Applies at once; also on Fusion Settings → Controller.
* Gamepad (`[Gamepad] sPadGlyphs = "auto"`, `sPadGlyphColors = "hud"`) - Which button icons a controller shows. `sPadGlyphs` is `auto` (PlayStation when a Sony pad is connected, else Xbox), `xbox` or `playstation`; Steam Input can make a DualSense look like an Xbox pad. The game's own menus stay Xbox. `sPadGlyphColors` is `hud` (outlines, symbols and labels in the HUD colour) or `colored` (the controller's own colours). Restart required.
* Gamepad pointer (`[Gamepad] fDeadzone = 0.2`, `fCursorSpeed = 800.0`, `fPanSpeed = 1000.0`, `fExponent = 1.0`, `fPointerMultiplier = 1.5`) - How the right stick moves the pointer and pans maps. `fDeadzone` is 0 to 0.9. `fCursorSpeed` and `fPanSpeed` are 100 to 5000. `fExponent` is 0.5 to 3 (higher is gentler near the centre). `fPointerMultiplier` is 0.5 to 4 and scales the pointer on every Fusion window; the map's Cursor speed option sets it. Restart required.
* Performance (`[Performance] iMode = 0`, `fAnchorX = 1.0`, `fAnchorY = 0.0`, `fCaptureSeconds = 30.0`, `fCaptureDelay = 0.0`, `fOverlayWidth = 0.5`, `fOverlayOpacity = 0.8`, `sPinned = ""`, `sUnpinned = ""`) - The performance overlay and captures. `iMode` is 0 off, 1 compact, 2 expanded, 3 full. `fAnchorX` and `fAnchorY` place the overlay from 0 to 1 across the screen. `fCaptureSeconds` is 0 to 3600 and `fCaptureDelay` 0 to 600 seconds. `fOverlayWidth` is 0.15 to 1.0 of the screen and `fOverlayOpacity` 0 to 1. `sPinned` and `sUnpinned` list the metrics you pinned or unpinned; the overlay writes them.

## License

Copyright (C) 2026 Bryant21

Fusion Framework is free software: you can redistribute it and/or modify it under the terms of the
GNU General Public License as published by the Free Software Foundation, either version 3 of the
License, or (at your option) any later version (`GPL-3.0-or-later`). See [LICENSE](LICENSE).

MinHook keeps its own license ([vendor/minhook/LICENSE.txt](vendor/minhook/LICENSE.txt)); bundled fonts
and the build dependencies keep theirs ([THIRD_PARTY.md](THIRD_PARTY.md)). How AI tools
were used: [AI_CONTRIBUTIONS.md](AI_CONTRIBUTIONS.md).
