#pragma once

// B21_Stash and B21_PowerArmor were folded into the framework. If one of their DLLs still loads, it runs its own
// feature and the framework's copy stays off, so no hook or network runs twice.
namespace fusionframework::legacy {

enum class Mod { kStash, kPowerArmor };

// Notes which old DLLs loaded. kPostLoad, before the features read DllLoaded.
void DetectDlls();

bool DllLoaded(Mod mod);

} // namespace fusionframework::legacy
