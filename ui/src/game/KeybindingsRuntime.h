#pragma once
#include "client/ChordEditor.h"
#include <string>
#include <string_view>
#include "fusionui/Abi.h"
namespace RE { class ButtonEvent; }
namespace fusionui::game::KeybindingsRuntime {
    bool Register(const FUSIONUI_KeybindingProvider& provider);
    bool RegisterHotkey(const char* provider, const char* label, keys::Hotkey hotkey, std::function<void()> pressed);
    bool RegisterHandledHotkey(const char* provider, const char* label, keys::Hotkey hotkey, std::function<void(keys::Binding&)> describe);
    keys::Chord HotkeyChord(std::string_view provider, std::string_view id);
    bool DrawHotkey(std::string_view provider, const char* id, const std::function<bool(const char*)>& button);
    void SetHotkey(const char* provider, const char* id, keys::Chord chord);
    std::string HotkeyLabel(std::string_view key);
    void Start();
    void OnButton(const RE::ButtonEvent& event);
    void Refresh();  // game thread
    keys::Editing Edit();
}
