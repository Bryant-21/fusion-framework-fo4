#pragma once

// Power armor storage, moved in from B21_PowerArmor: COLLECT turns a frame into a chassis item, a dropped chassis
// places the frame again, and frames can return by themselves. The state lives in the FusionFramework.esl quest's
// script (FusionFramework:PowerArmorStorage); this side pushes settings into it and bridges placement.
namespace fusionframework::powerarmor::storage {

// Binds FusionFramework:PowerArmorNative. Call at plugin load.
bool RegisterPapyrus();

// Registers frame collection with FusionPapyrus (Fusion:FO76.CollectPowerArmor) unless B21_PowerArmor.dll runs it. kPostLoad.
void ProvideFusionPapyrus();

// Unless B21_PowerArmor.dll runs power armor storage or FusionFramework.esl is missing: finds the shared stash, adds the
// Contraptions displays to the dock list when that DLC is loaded, registers the Fusion HUD provider, watches the pause
// menu so a settings change reaches the quest script, and installs the placement session. Registers the settings page
// either way. kGameDataReady.
void Install();

// Pushes the current settings into the quest script. Call at kPostLoadGame / kNewGame.
void OnGameLoaded();

} // namespace fusionframework::powerarmor::storage
