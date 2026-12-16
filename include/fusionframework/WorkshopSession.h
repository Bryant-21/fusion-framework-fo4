#pragma once
// Effects on the player and the world that last while workshop mode is open, and are taken back when it closes. None
// are written into a save: the lasting ones come off while the game saves and go back on after.
#include <cstdint>

namespace fusionframework::workshop::session {
enum Effect : std::uint32_t {
    kInvisible = 1u << 0,  // the player's Invisibility actor value, as a stealth field: enemies lose track
    kNoFallDamage = 1u << 1,  // and for 5 seconds after leaving workshop mode
    kUnlimitedCarry = 1u << 2,  // no over-encumbrance
    kClearWeather = 1u << 3,  // outdoors: clear skies until workshop mode closes
    kFreezeTime = 1u << 4,  // the world stands still (the frozen time of the free camera)
    // The workshop's own free build switch (the WorkshopAllowFreeBuild keyword on its workbench): no cost and nothing
    // back from a scrap, without god mode. Every affordability check that asks Workshop::FreeBuild() follows it.
    kFreeBuild = 1u << 5,
};

// Main thread, kGameDataReady or later. Replaces the effects wanted; while workshop mode is open they change at once.
void Set(std::uint32_t effects);
// The effects in force now.
std::uint32_t Applied();
}
