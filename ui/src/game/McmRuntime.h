#pragma once
#include "core/Keybindings.h"
#include <string_view>
namespace fusionui::game::McmRuntime {
    void RegisterPapyrus();
    void Start();
    bool Enabled();  // false when the real MCM or F4SE Menu Framework provides MCM
    bool HotkeysAllowed();
    void OnKey(int code, int modifiers, bool down, float held);
    bool SetKey(std::string_view mod, std::string_view id, keys::Chord chord);
    // Appends every MCM keybind, unbound ones included; returns how many. With the real MCM they come from its files, read
    // again unless `readFiles` is off.
    std::size_t AddCatalog(keys::Snapshot& snapshot, bool readFiles);
}
