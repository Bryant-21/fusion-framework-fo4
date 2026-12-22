#pragma once
#include <cstdint>

// Exterior regions in a common grid, in 4096-unit cells. Add the offset to local coordinates.
// West and south are inclusive, east and north exclusive. Bounds are local, before the offset.
struct FusionWorld_Region {
    std::uint32_t world;
    std::int32_t x, y;
    std::int32_t west, south, east, north;
};

// Called before an on-foot border crossing with the translated player position.
// Returns the supporting ship's reference ID to preserve altitude, or zero on foot.
using FusionWorld_DeckTransfer = std::uint32_t (*)(std::uint32_t destination, float x, float y, float z);

struct FusionWorld_Api {
    std::uint32_t size;
    // Game thread after game data is ready. Only installed worlds appear in the returned array.
    std::uint32_t (*regions)(const FusionWorld_Region** out);
    // Game thread. Fusion Vehicles supplies the deck handler for planned airship routes.
    void (*setDeckTransfer)(FusionWorld_DeckTransfer handler);
};

inline constexpr const char* kFusionWorldApi = "FusionWorld";
