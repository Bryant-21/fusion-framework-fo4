#pragma once
// The R) choice beside the activate prompt, shared by every B21 mod that lists one. FO4 already has a second
// activate prompt: a perk's Activate choice turns the rollover into E) default, R) choice. On a quick-loot list, where R
// transfers, the choice (a perk's too) is on the player's VATS control (Jump when VATS has no key). FusionFramework.dll owns the
// ActivateChoiceListener hooks; they are installed with the first provider. Register at load, main thread.
#include <cstdint>
#include <string_view>

#include <RE/Fallout.h>

namespace RE {
class ButtonEvent;
}

namespace fusionframework::activatechoices {
struct Provider {
    // Every crosshair change, main thread. The label to show for the picked reference, or empty when this provider has
    // none; `target` starts as the picked reference and may be set
    // to the one `chosen` acts on (a wreck for its loot container). `listedChoices` is the engine's list size
    // (perks' choices): a label takes their place, so give none over them unless the reference is the provider's own.
    std::string_view (*offer)(RE::TESObjectREFR& picked, std::uint32_t listedChoices, RE::ObjectRefHandle& target);
    void (*chosen)(RE::TESObjectREFR& target);
};
// The first provider by ascending `order` with a label shows it.
bool AddProvider(std::int32_t order, Provider provider);

// The R) choice's own key and controller button (Fusion Settings > Keybindings, shared by every mod); unbound, it
// follows the Reload control. The hotkeys' names, for fusionui::keys::HotkeyEditor on a page of your own.
inline constexpr const char* kHotkeyProvider = "FusionFramework";
inline constexpr const char* kSecondPromptKey = "SecondPrompt";
inline constexpr const char* kSecondPromptPad = "SecondPromptPad";
// The prompt's key now, in fusionui::keys::Hotkey codes; 0 when there is none. Any thread.
int SecondPromptKey(bool gamepad);

// For a prompt the ReadyWeapon control answers (input::Button::kReadyWeapon) and no choice lists, as a holotape's Play.
// `answers`: whether `picked`, under the crosshair, has one; the player's own key then reaches the ReadyWeapon handler too.
void AddReadyWeaponPrompt(bool (*answers)(RE::TESObjectREFR& picked));
// Whether an event in a kReadyWeapon handler is the prompt's key; false for Reload while the prompt has a key of its own.
bool IsSecondPrompt(const RE::ButtonEvent& event);
}
