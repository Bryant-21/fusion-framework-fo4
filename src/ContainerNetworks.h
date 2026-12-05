#pragma once
#include <cstdint>
#include <vector>

namespace fusionframework::networks {

// Rebuilds every network from the save that was just loaded. kPostLoadGame (with data) and kNewGame: every
// snapshot held describes the previous session, and pulling against it would fabricate transfers. Does nothing
// while no network was added.
void OnGameLoaded();

// Networks whose home crafting benches read.
std::vector<std::uint32_t> WorkbenchSources();

// The WorkbenchMenuBase::BuildSharedContainer detour; no other DLL may hook it. Once, from the first Add of a
// workbench source.
bool InstallWorkbench();

}  // namespace fusionframework::networks
