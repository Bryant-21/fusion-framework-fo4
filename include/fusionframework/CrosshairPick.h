#pragma once
// The reference under the crosshair, shared by every B21 mod that answers for another one (a wreck for its loot
// container). FusionFramework.dll owns ViewCaster::UpdatePickRef's two FindReferenceFor3D calls; they are hooked with
// the first filter. Mods never patch those calls themselves: two owners could not both check that they are the game's.
#include <cstdint>

namespace RE { class TESObjectREFR; }

namespace fusionframework::crosshair {
enum class Cast : std::uint8_t {
    kActivate,  // names what the crosshair is on, for the activate prompt
    kSight      // checks that nothing stands in front of it
};
// Main thread, every crosshair update. Gets what the game, or the filter before it, found (null for nothing, or for a
// precombined mesh) and returns what to use instead, or the same. The game takes its own reference count.
using Filter = RE::TESObjectREFR* (*)(RE::TESObjectREFR* found, Cast cast);
// Filters run in ascending `order`. False when the game's code is not as expected: the filter then never runs.
bool AddFilter(std::int32_t order, Filter filter);
}
