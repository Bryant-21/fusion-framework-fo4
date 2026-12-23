#pragma once

namespace RE { class TESObjectREFR; }

// The shared stash, moved in from B21_Stash: stash, scrap and ammo networks (fusionframework/ContainerNetworks.h) read
// from the catalogs in F4SE/Plugins/FusionFramework/Stash/, behind the B21_Stash contract (contracts/B21Stash.h).
namespace fusionframework::stash {

// Offers the contract and the FusionPapyrus "Stash" provider unless B21_Stash.dll runs the stash. kPostLoad.
void OnPostLoad();

// Adds the networks while [Stash] sSharedStash is on and B21_Stash.dll is not loaded; registers the settings page.
// kGameDataReady.
void Install();

// True once Install read a catalog that turns the stash and power armor storage on. Any thread.
bool StorageRequested();

// The stash network's home, whose inventory is the shared stash; null while off or until a save is loaded.
RE::TESObjectREFR* StashHome();

// True for the home and every container mirroring the stash.
bool IsStashMember(const RE::TESObjectREFR* ref);

// True while the optional stash weight limit is on and the stash has reached it.
bool StashFull();

// Registers each given reference with its network and reconciles it; any may be null.
void SyncCamp(RE::TESObjectREFR* stash, RE::TESObjectREFR* scrap, RE::TESObjectREFR* ammo);

} // namespace fusionframework::stash
