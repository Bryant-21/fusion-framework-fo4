#pragma once
#include "Api.h"

namespace fusionframework::terrain {
// World coordinates. Left and bottom are aligned to 2048, dimensions count LAND quadrants.
// Keep this descriptor and its callbacks stable until Restore. Return the original Z outside your edit.
struct Region {
    int left, bottom, columns, rows;
    float (*height)(float x, float y, float originalZ);
    bool (*maskLod)(float x, float y){};
};

// Return true only inside a currently open, dry passage with a solid floor.
// Called from physics as well as gameplay. Use thread-safe state and no game calls.
using Passage = bool (*)(float x, float y, float z, float& floorZ);
using GrassMask = bool (*)(float x, float y);

struct Api {
    std::uint32_t size;
    // Game thread. Repeat near the edit to handle streaming. False means the region isn't active.
    bool (*Apply)(const Region&);
    // Before changing worldspace, loading a save or changing the edit.
    void (*Restore)(const Region&);
    // Optional. Register a process-lifetime callback at game data ready.
    bool (*RegisterPassage)(Passage);
    // Register at game data ready, before exterior streaming. True skips this DenseLand instance.
    // The callback runs on grass workers and must check the active world and repair state.
    void (*RegisterGrassMask)(GrassMask);
};
inline constexpr auto kApi = "FusionFramework.TerrainEdits";
inline const Api* Get() { return api::Find<Api>(kApi); }
}
