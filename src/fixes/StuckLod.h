#pragma once

// Releases a loaded cell whose count of queued distant objects never reached zero, so the game hides its distant
// objects (docs/fixes/stuck-lod.md).
namespace fusionfixes::stucklod {
    // At kGameDataReady.
    void Install();
    // kPreLoadGame / kNewGame: the waits belong to the world that is going away.
    void Reset();
}
