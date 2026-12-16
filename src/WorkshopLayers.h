#pragma once
#include <cstdint>

namespace F4SE { class SerializationInterface; }

namespace fusionframework::workshop::layers {
// kPreSaveGame / kPostSaveGame: hidden layers show while the game saves, so no save keeps them off.
void BeforeSave();
void AfterSave();
// FusionFramework's co-save ('FFWK'), record 'WLAY'.
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}
