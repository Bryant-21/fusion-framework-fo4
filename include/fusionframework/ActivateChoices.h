#pragma once
// The R) choice beside the activate prompt, shared by every B21 mod that lists one. FO4 already has a second
// activate prompt: a perk's Activate choice turns the rollover into E) default, R) choice. On a quick-loot list, where R
// transfers, the choice (a perk's too) is on the player's VATS control (Jump when VATS has no key). FusionFramework.dll owns the
// ActivateChoiceListener hooks; they are installed with the first provider. Register at load, main thread.
#include <cstdint>
#include <string_view>

#include <RE/Fallout.h>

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
}
