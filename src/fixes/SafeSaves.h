#pragma once

namespace fusionfixes::safesaves {
    // [Fixes] bSaveWriteCheck: a save that did not reach the disk is dropped and the older one stays.
    void InstallWriteCheck();
    // [Fixes] bCutOffSaves: a save file whose end is missing is refused instead of freezing the game.
    void InstallLoadCheck();
}
