#pragma once
#include "fusionui/Abi.h"
#include "fusionui/Keybindings.h"
#include <map>
#include <mutex>
#include <nlohmann/json.hpp>

namespace fusionui::keys {
    enum class Collision { None, Possible, Overlap };
    struct Conflict { std::size_t first{}, second{}; Collision kind{}; };
    struct Source { std::string id, label, status; std::size_t count{}; };
    struct Chord { int key{}, modifiers{}; bool operator==(const Chord&) const = default; };  // Hotkey codes
    // A binding the player may change here. Owner "MCM" is an MCM keybind (provider = its mod), else a RegisterHotkey one.
    struct Editable { std::string owner, provider, id; Chord chord, fallback; bool handled{}; };  // handled: RegisterHandledHotkey
    struct Snapshot {
        std::vector<Binding> bindings;
        std::map<std::size_t, Editable> editable;  // by binding index
        std::vector<Conflict> conflicts;
        std::vector<Source> sources;
        std::vector<std::string> undisclosed;
    };
    // A gamepad button (Hotkey code) went down or up, for HeldModifiers. Game input thread.
    void NotePadButton(int key, bool down);
    // HeldModifiers, leaving out gamepad button `except` (the one being pressed).
    int HeldModifiersBut(int except);
    Collision Compare(const Binding& first, const Binding& second);
    std::vector<Conflict> Conflicts(const std::vector<Binding>& bindings);
    // Bindings that share a candidate's key while playing.
    std::vector<std::size_t> Rivals(const Snapshot& snapshot, const Binding& candidate);
    bool InContext(const Binding& binding, std::string_view context);
    void DescribeGameActivation(Binding& binding, std::string_view context);
    nlohmann::json Encode(const std::vector<Binding>& bindings);
    std::vector<Binding> Decode(const nlohmann::json& json, std::string_view source);

    class Providers {
    public:
        bool Add(const FUSIONUI_KeybindingProvider& provider);
        Snapshot Read() const;
    private:
        struct Provider { std::string id, label; void* user{}; const char* (*snapshot)(void*){}; };
        mutable std::mutex mutex_;
        std::vector<Provider> providers_;
    };
}
