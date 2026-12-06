#pragma once
#include <cstdint>
#include <vector>

namespace fusionframework::networks {

// kPostLoadGame (with data) and kNewGame: every snapshot held describes the previous session, and pulling against it
// would fabricate transfers.
void OnGameLoaded();

std::vector<std::uint32_t> WorkbenchSources();

// The WorkbenchMenuBase::BuildSharedContainer detour; no other DLL may hook it. Once, from the first Add of a
// workbench source.
bool InstallWorkbench();

}  // namespace fusionframework::networks
