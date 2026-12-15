#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace fusionui::keys {
    struct Binding {
        std::string id, label, source;
        int key{}, modifiers{};
        bool exactModifiers{};
        std::vector<std::string> contexts;
        std::string trigger = "unknown", conditions;
    };

    // Macro codes: keyboard scan codes, mouse 256..265, Xbox 266..281. Zero is unbound.
    // Empty contexts mean unknown scope; "*" means all states. Callbacks run on the game thread.
    bool Register(const char* provider, const char* label, std::function<std::vector<Binding>()> snapshot);
    // A key the player rebinds on the Keybindings page; saved in FusionUI.toml [Hotkeys]. `key` is a Win32 virtual key,
    // mouse 256+ or gamepad 266+. `pressed` runs on the game thread, never over a pausing menu, a Fusion window or text entry.
    struct Hotkey { std::string id, label; int key{}, modifiers{}; };
    bool RegisterHotkey(const char* provider, const char* label, Hotkey hotkey, std::function<void()> pressed);
    // A rebindable key the caller acts on itself, so it can time a hold or keep the press from the game. `describe` fills in
    // the row's trigger and conditions for its current key, on the game thread; it must not call back into this namespace.
    bool RegisterHandledHotkey(const char* provider, const char* label, Hotkey hotkey, std::function<void(Binding&)> describe);
    // A hotkey's current key and modifiers, in Hotkey codes; {0, 0} is unbound. Any thread.
    std::pair<int, int> CurrentHotkey(const char* provider, const char* id);
    // Draws a registered hotkey's key button with Clear, as on the Keybindings page, for a page of your own; the player's
    // choice is saved as the same setting. `button` draws each button in your page's look (default: the modern one).
    // True while it waits for the new key: leave your own shortcuts alone in that frame.
    bool HotkeyEditor(const char* provider, const char* id, const std::function<bool(const char* label)>& button = {});
    int FromVirtualKey(unsigned int key);
    // Hotkey and MCM codes to macro codes.
    int FromKeyCode(int code);
    int FromGamepadMask(unsigned int mask);
    std::string KeyName(int key);
    std::string ChordName(const Binding& binding);
}
