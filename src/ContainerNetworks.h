#pragma once
#include <cstdint>
#include <vector>

namespace F4SE { class SerializationInterface; }

namespace fusionframework::networks {

// kPostLoadGame (with data) and kNewGame: every snapshot held describes the previous session, and pulling against it
// would fabricate transfers.
void OnGameLoaded();

// kPreSaveGame: every queued change is folded in and every member caught up. A member saved behind the shared state
// would still hold items taken elsewhere, and adopting it after a load would duplicate them.
void OnPreSave();

// Which boxes have joined: without it a box filled before its network was on looks like an outdated mirror.
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();

std::vector<std::uint32_t> WorkbenchSources();

// The WorkbenchMenuBase::BuildSharedContainer detour; no other DLL may hook it. Once, from the first Add of a
// workbench source.
bool InstallWorkbench();

// A network member a crafting bench reads; reconciled when the bench menu closes.
void NoteBenchSource(std::uint32_t form_id);

}  // namespace fusionframework::networks
