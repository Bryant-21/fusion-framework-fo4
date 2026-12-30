# Container networks

A container network links containers so they all show one inventory: put an item in one member and it is in every
member. The framework's shared stash, scrapbox and ammo box (moved in from B21_Stash) are three networks. API: `include/fusionframework/ContainerNetworks.h`.

## How it works

- Each network has a **home**: a persistent reference (usually a container in a holding cell) whose inventory *is*
  the shared inventory. There is no side file; the save holds the home's contents, so a load can never bring a
  network out of step with its save.
- **Members** are the containers that mirror it. They join by base form or keyword (see `Network` in the header):
  `built` and `keywords` only for containers the player built, `anywhere` for every reference of the base,
  `workshops` as anywhere and kept registered while unloaded so workshop production still reaches the network.
- A change to a member reconciles that member and the home (and a loaded `workshops` member, which benches and build
  mode read without opening it), so it costs the same however many members the network has. Every other member
  catches up when the crosshair rests on it, its container menu opens or it loads, and all of them before a save. A
  move between two members reconciles both. A closed crafting bench, workshop or container menu reconciles the members
  the bench read and a `workbenchSource` network's home and workshop members.
- The first time a box joins, what it holds goes into the network, past the weight limit if need be (nothing more fits
  until it is below again); what `accepts` refuses stays in the box. The co-save lists the boxes that have joined: later
  loads only mirror into them. A box missing from the list of a save without one, or of a network whose home changed,
  may hold an old mirror, so it adds only what the network lacks.
- A network that is off keeps its list: every save writes it again. What goes into a listed box meanwhile is counted per
  item, and the network takes that much from the box when it is on again, past the limit if need be. What comes out of a
  box while its network is off never comes off the network. The limits of this are in `docs/status/container-networks.md`.
- Items keep their mods, legendary effects, custom names and condition.
- `accepts` filters deposits; a refused item goes back to the player with `rejectMessage`. `weightLimit` (pounds)
  hands back what would go over it, with `fullMessage`. A filter never deletes what an old box already held.
- `workbenchSource`: every crafting bench reads the home as a component source, after the player's inventory.
- Networks are independent: an item in one never shows up in another. A container belongs to the first network
  that lists it.

## Adding a network

Call `Add` at kGameDataReady on the main thread, after resolving your forms. The first call installs the framework's
sinks; until then the framework hooks nothing. `Add` returns the network id, or nullopt without a name or home.

```cpp
#include "fusionframework/ContainerNetworks.h"
#include "fusionframework/FormLookup.h"

namespace networks = fusionframework::networks;
std::optional<std::uint32_t> ammoNetwork;

void OnGameDataReady()
{
    networks::Network ammo{
        .name = "MyMod ammo",
        .home = fusionframework::forms::LookupFormID(0x000801, "MyMod.esp"),
        .accepts = [](const RE::TESForm* form) { return form->Is(RE::ENUM_FORM_ID::kAMMO); },
        .rejectMessage = [] { return std::string{ "Only ammo fits here." }; },
    };
    ammo.anywhere.push_back(fusionframework::forms::LookupForm<RE::TESObjectCONT>(0x000802, "MyMod.esp"));
    ammoNetwork = networks::Add(std::move(ammo));
}
```

The message callbacks run when the message shows, so translate inside them (`fusionframework::translations::Text`)
and a language switch applies at once. `weightLimit` is read per deposit, so a settings change applies at once too.

## Afterwards

- `Home(id)`: the home reference, null until a save is loaded.
- `NetworkOf(ref)`: the network a reference is the home or a member of.
- `Sync(id, ref)`: registers a persistent container your mod created at runtime and reconciles it on the next task.
- `Full(id)`: the network has a weight limit and has reached it.

The framework rebuilds every network from its home on kPostLoadGame and kNewGame; mods do nothing there. Log lines
go to FusionFramework's log as `networks[<name>]: ...`.
