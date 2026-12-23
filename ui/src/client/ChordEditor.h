#pragma once
#include "client/KeyCapture.h"
#include "core/Keybindings.h"

#include <functional>
#include <memory>
#include <optional>

namespace fusionui::keys {
    // What a page needs to check a new key against every other one and to take it from them.
    struct Editing {
        std::shared_ptr<const Snapshot> snapshot;
        std::function<void(const Editable&, Chord)> set;
    };

    // The key button every hotkey row uses: click, press the new key, and choose what to do when something has it already.
    class ChordEditor {
    public:
        // `self` names the binding (id, source) so it is not its own rival. A `handled` key may keep the press from its rivals. Returns the new chord once.
        // `button` replaces the modern one where the page has its own look.
        std::optional<Chord> Draw(Chord current, const Binding& self, const Editing* editing, Chord fallback = {}, bool handled = false,
                                  const std::function<bool(const char* label)>& button = {});
        void Cancel() { active_ = 0; capture_ = client::KeyCapture::Idle; }
        bool Capturing() const { return capture_ != client::KeyCapture::Idle; }
    private:
        ImGuiID active_{};
        client::KeyCapture capture_{};
        Chord picked_{};
        std::vector<std::size_t> rivals_;
        std::shared_ptr<const Snapshot> against_;
    };
}
