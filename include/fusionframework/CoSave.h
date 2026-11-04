#pragma once
// A plugin's F4SE co-save: one serialization ID per DLL, handlers per feature. Compiled into each consumer
// (fusionframework_use()), because F4SE hands every plugin its own serialization interface.
//
// Load offers each record to the handlers in Add order; a record nobody claims is kept and written back on the
// next save, so data from a newer build or a feature that moved out survives a round trip. List tags that must
// be dropped instead as `retired`.
#include <cstdint>
#include <initializer_list>

namespace F4SE { class SerializationInterface; }

namespace fusionframework::cosave {
struct Handler {
    void (*save)(const F4SE::SerializationInterface*){};
    // True when the record was this handler's (read or deliberately skipped).
    bool (*load)(const F4SE::SerializationInterface*, std::uint32_t type, std::uint32_t version, std::uint32_t length){};
    // Before a load and on a new game.
    void (*revert)(){};
};

// Before Register. Handlers run in this order for save, load and revert.
void Add(const Handler& handler);
// Plugin load (after F4SE::Init). `id` is the plugin's four-character serialization ID.
bool Register(std::uint32_t id, std::initializer_list<std::uint32_t> retired = {});
}
