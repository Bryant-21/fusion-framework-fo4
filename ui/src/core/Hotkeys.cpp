#include "core/Hotkeys.h"

#include <algorithm>

namespace fusionui::keys {
    namespace {
        auto Named(std::string_view provider, std::string_view id) {
            return [=](const OwnHotkey& own) { return own.provider == provider && own.hotkey.id == id; };
        }
    }

    bool Hotkeys::Add(OwnHotkey own) {
        std::scoped_lock lock(mutex_);
        if (std::ranges::any_of(hotkeys_, Named(own.provider, own.hotkey.id))) return false;
        hotkeys_.push_back(std::move(own));
        return true;
    }

    std::vector<OwnHotkey> Hotkeys::All() const {
        std::scoped_lock lock(mutex_);
        return hotkeys_;
    }

    std::optional<OwnHotkey> Hotkeys::Find(std::string_view provider, std::string_view id) const {
        std::scoped_lock lock(mutex_);
        const auto own = std::ranges::find_if(hotkeys_, Named(provider, id));
        return own == hotkeys_.end() ? std::nullopt : std::optional(*own);
    }

    Chord Hotkeys::ChordOf(std::string_view provider, std::string_view id) const {
        std::scoped_lock lock(mutex_);
        const auto own = std::ranges::find_if(hotkeys_, Named(provider, id));
        return own == hotkeys_.end() ? Chord{} : own->chord;
    }

    std::vector<std::function<void()>> Hotkeys::PressedBy(Chord chord) const {
        std::vector<std::function<void()>> pressed;
        std::scoped_lock lock(mutex_);
        for (const auto& own : hotkeys_) if (own.pressed && own.chord.key && own.chord == chord) pressed.push_back(own.pressed);
        return pressed;
    }

    void Hotkeys::Set(std::string_view provider, std::string_view id, Chord chord) {
        std::string key;
        {
            std::scoped_lock lock(mutex_);
            const auto own = std::ranges::find_if(hotkeys_, Named(provider, id));
            if (own == hotkeys_.end()) return;
            own->chord = chord;
            key = own->Key();
        }
        save_(key, chord);
    }
}
