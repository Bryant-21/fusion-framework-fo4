#pragma once

// Keeps boxes that cover the whole view out of the game's own culling of sun shadow casters
// (docs/fixes/sun-shadow-casters.md).
namespace fusionfixes::suncasters {
    // At kGameDataReady, when every other plugin is loaded. [Fixes] bSunShadowCasters then acts at once.
    void Install();
}
