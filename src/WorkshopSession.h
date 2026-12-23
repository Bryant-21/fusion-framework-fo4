#pragma once

namespace fusionframework::workshop::session {
// kPreSaveGame / kPostSaveGame: the effects a save would keep come off while it is written.
void BeforeSave();
void AfterSave();
// kPreLoadGame and kNewGame: everything comes off.
void Revert();
}
