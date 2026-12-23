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
    // Modifiers: Shift 1, Ctrl 2, Alt 4, and for a controller chord the gamepad button held first, as PadHeld(button):
    // View + A is {276, PadHeld(271)}.
    constexpr int PadHeld(int button) { return button >= 266 && button < 282 ? (button - 265) << 8 : 0; }
    // The gamepad button a hotkey's modifiers hold first; 0 for none.
    constexpr int HeldPadButton(int modifiers) { return (modifiers >> 8) & 0x1F ? 265 + ((modifiers >> 8) & 0x1F) : 0; }
    // The modifiers held now, in that form (the gamepad button held longest); a hotkey with modifiers is down when they
    // equal it. Any thread.
    int HeldModifiers();
    // Draws a registered hotkey's key button with Clear, as on the Keybindings page, for a page of your own; the player's
    // choice is saved as the same setting. `button` draws each button in your page's look (default: the modern one).
    // True while it waits for the new key: leave your own shortcuts alone in that frame.
    bool HotkeyEditor(const char* provider, const char* id, const std::function<bool(const char* label)>& button = {});
    // For a key read inside your own Fusion window's Draw, where the window has the input: true on the frame the hotkey's
    // current key goes down (`repeat`: and while it repeats), with exactly its modifiers held. A pad button ignores the
    // keyboard's, and of a controller chord its first button must be down.
    bool HotkeyPressed(const char* provider, const char* id, bool repeat = false);
    // The same, while the key is held.
    bool HotkeyDown(const char* provider, const char* id);
    int FromVirtualKey(unsigned int key);
    // Hotkey and MCM codes to macro codes.
    int FromKeyCode(int code);
    int FromGamepadMask(unsigned int mask);
    // A gamepad Hotkey code (266+) as the engine's RE::BS_BUTTON_CODE (0x10000 | XInput button); 0 for any other code.
    unsigned int GamepadButtonCode(int key);
    // A gamepad Hotkey code's BSButtonHintData name ("Xenon_A", "Xenon_L3", "_DPad_Up"); empty for any other code.
    std::string PadHintName(int key);
    std::string KeyName(int key);
    std::string ChordName(const Binding& binding);
}
