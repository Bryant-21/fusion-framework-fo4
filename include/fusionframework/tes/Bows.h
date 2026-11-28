#pragma once

#include <cstdint>

namespace RE {
class Actor;
class TESObjectWEAP;
}

// Source-game bows and crossbows (moved from Northern Fables): the weapons and arrows/bolts of every
// Data/F4SE/Plugins/FusionFramework/Weapons/<plugin>.json whose plugin is loaded. A cataloged bow in an actor's right hand
// is kept loaded with compatible ammunition and fires on the source graph's arrowRelease event (graph or animation bridge).
// [Bows] in FusionFramework.toml switches it and its Skyrim stagger. Nothing hooks or ticks without a catalog.
namespace fusionframework::tes::bows {
// Skyrim WEAP DNAM animation type of a cataloged weapon (1-6 melee, 7 bow, 9 crossbow).
struct WeaponInfo {
    std::uint8_t animationType{};
    bool dwarven{};
};
// Any thread, kGameDataReady or later.
bool Cataloged();
const WeaponInfo* Find(const RE::TESObjectWEAP* weapon);
// The equip index holds cataloged ammunition compatible with `animationType` and in stock.
bool Loaded(RE::Actor& actor, std::uint32_t equipIndex, std::uint8_t animationType);
// One shot of the cataloged bow or crossbow in the actor's hand, queued to the main thread; repeats within 150 ms are dropped.
void Fire(RE::Actor& actor);
}
