#pragma once
#include <cstdint>

namespace F4SE { class SerializationInterface; }

namespace fusionframework::precombined::internal {
inline bool devObjectTables = false;
void InstallVisibility();
bool RestoreOwned(std::uint32_t ref, const char* owner);
// Starts the once-a-frame work (reading meshes back, freeing masks, hiding again), the first time there is any.
void Wake();
// Once a frame: reads back what the GPU has finished, and forgets meshes the game let go.
void UpdateMeshes();

void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
