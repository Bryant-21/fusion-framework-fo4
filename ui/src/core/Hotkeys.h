#pragma once
#include "core/Keybindings.h"

#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::keys {
    struct OwnHotkey {
        std::string provider, source;
        Hotkey hotkey;
        Chord chord;
        std::function<void()> pressed;
        std::function<void(Binding&)> describe;
        std::string Key() const { return provider + "." + hotkey.id; }
    };

    // The hotkeys mods registered. Any thread. Every key press and many drawn frames look here, so neither a save nor a
    // mod's callback runs while the lock is held.
    class Hotkeys {
    public:
        using SaveChord = std::function<void(const std::string& key, Chord chord)>;
        explicit Hotkeys(SaveChord save) : save_(std::move(save)) {}
        bool Add(OwnHotkey own);
        std::vector<OwnHotkey> All() const;
        std::optional<OwnHotkey> Find(std::string_view provider, std::string_view id) const;
        Chord ChordOf(std::string_view provider, std::string_view id) const;
        std::vector<std::function<void()>> PressedBy(Chord chord) const;
        void Set(std::string_view provider, std::string_view id, Chord chord);
    private:
        mutable std::mutex mutex_;
        std::vector<OwnHotkey> hotkeys_;
        SaveChord save_;
    };
}
