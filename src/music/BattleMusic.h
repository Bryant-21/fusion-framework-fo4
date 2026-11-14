#pragma once
// Battle swap: converted games play their own combat music in their own worlds (docs/battle-music.md). Nothing is
// hooked unless a catalog in Data/F4SE/Plugins/FusionFramework/BattleMusic/ names a loaded plugin and music type.
namespace fusionframework::battlemusic {
// At kGameDataReady.
void Install();
}
