#pragma once
// Vendor stock, shared by every B21 mod that changes what vendors sell. FusionFramework.dll chains
// BarterMenu's update (vfunc 0x20) once and tracks each vendor chest's day reset in its own co-save, so a
// restock is seen as new exactly once however many mods stock it. Register at kGameDataReady, main thread.
#include <cstdint>
#include <span>

namespace RE {
class BarterMenu;
class TESFaction;
class TESObjectREFR;
}

namespace fusionframework::vendors {
struct Update {
    RE::BarterMenu* menu{};
    // The vendor chest and the vendor factions that stock it; null and empty for a non-vendor barter.
    RE::TESObjectREFR* chest{};
    std::span<RE::TESFaction* const> factions;
    std::uint32_t reset{};    // the factions' latest lastDayReset
    bool newStock{};          // first update since that reset
    bool firstUpdate{};       // first update of this menu
};

// Main thread, after every outermost BarterMenu update. True when the chest changed: the menu then re-reads it.
using Listener = bool (*)(const Update& update);
// Listeners run in ascending `order`.
bool AddListener(std::int32_t order, Listener listener);
}
