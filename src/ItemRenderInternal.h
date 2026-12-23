#pragma once
// The plugin's own calls into ItemRender.cpp.
namespace fusionframework::itemrender {
// kGameDataReady: works the queue each game frame.
void Install();
// kPreLoadGame / kNewGame: drops queued renders; created forms' renders get new keys.
void BeforeLoad();
}
