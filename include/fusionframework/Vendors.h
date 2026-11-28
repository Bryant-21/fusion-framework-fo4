#pragma once
// Vendor stock, shared by every B21 mod that changes what vendors sell. FusionFramework.dll chains
// BarterMenu's update (vfunc 0x20) once and tracks each vendor chest's day reset in its own co-save, so a
// restock is seen as new exactly once however many mods stock it. Register at kGameDataReady, main thread.
#include "fusionframework/VendorRules.h"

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

// Quick trade, FO76's second activate prompt: looking at a vendor shows "R) Trade" (X on a pad) beside E, and Trade opens
// barter as the dialogue Trade option does. FusionFramework.dll offers it on every actor the engine's vendor test accepts
// ([QuickTrade] bEnabled). A mod with its own trade screen claims the references it serves (vending terminals, currency
// vendors) and opens that screen instead, or refuses a vendor whose trade it gates; claimed references keep Trade with
// bEnabled off. Main thread, both callbacks.
struct QuickTradeHandler {
    QuickTradeClaim (*claim)(RE::TESObjectREFR& target);  // every crosshair change, and again when Trade is picked
    void (*open)(RE::TESObjectREFR& target);              // after kOpen
};
// The first handler in ascending `order` that answers other than kNone decides. Register at kGameDataReady.
bool AddQuickTradeHandler(std::int32_t order, QuickTradeHandler handler);
}
