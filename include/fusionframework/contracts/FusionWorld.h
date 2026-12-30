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

// A railway across generated country, in the local coordinates of the world the player is in. Heights are those of the rail heads.
struct FusionWorld_RailPoint {
    float x, y, z;
    float along;  // units from the start, the same in every world
};

struct FusionWorld_RailStop {
    const char* name;  // stays valid for the session
    std::uint64_t town;
    float along;
};

struct FusionWorld_Rail {
    std::uint64_t key;  // the same line in every world and every session
    // The installed worlds whose own tracks it joins, start and end. Zero where it ends at a town.
    std::uint32_t from, to;
    const FusionWorld_RailPoint* points;
    std::uint32_t pointCount;
    const FusionWorld_RailStop* stops;
    std::uint32_t stopCount;
};

// Something on the tracks, in the local coordinates of the world the player is in. A train closes its whole line to Fusion World's own.
struct FusionWorld_TrackBlock {
    float x, y, z;
    bool train;
};

enum FusionWorld_LabelKind : std::uint32_t { FusionWorld_Place, FusionWorld_Hamlet, FusionWorld_Town, FusionWorld_City };

// Something with a name in the generated country, at its atlas position in cells.
struct FusionWorld_Label {
    const char* name;
    double x, y;
    FusionWorld_LabelKind kind;
};

// A town the player has seen or a marked place they have been to.
struct FusionWorld_Destination {
    std::uint64_t key;  // the same in every session
    const char* name;
    double x, y;  // its atlas position in cells
    FusionWorld_LabelKind kind;
    std::uint16_t marker;  // the game's marker type
    bool discovered;       // the player can travel there
};

struct FusionWorld_Api {
    std::uint32_t size;
    // Game thread after game data is ready. Only installed worlds appear in the returned array.
    std::uint32_t (*regions)(const FusionWorld_Region** out);
    // Game thread. Fusion Vehicles supplies the deck handler for planned airship routes.
    void (*setDeckTransfer)(FusionWorld_DeckTransfer handler);
    // Newer versions only (check the size), all of the rest. Game thread.
    // The railways near the player and every line between installed worlds. They stay valid until `revision` changes,
    // which it does when lines come and go and with the player's world. Lines are planned in the background.
    std::uint32_t (*rails)(const FusionWorld_Rail** out, std::uint32_t* revision);
    // Like the deck handler, for trains. Asked first, also while the player drives: whoever returns an ID moves it.
    void (*setTrainTransfer)(FusionWorld_DeckTransfer handler);
    // Replaces what the last call named. Ignored in the first moments after a border, so repeat it now and then.
    void (*setTrackBlocks)(const FusionWorld_TrackBlock* blocks, std::uint32_t count);
    // Any thread but the game's: the first look at a stretch of country can take seconds.
    // Draws the generated country as a map into width x height RGBA pixels, north up. `west` and `north` are the atlas
    // position of the top left corner in cells. Installed worlds stay transparent. Without `wait`, country that has not
    // been planned yet comes without its roads and towns, and the result is false.
    bool (*drawMap)(double west, double north, double cellsPerPixel, std::uint32_t width, std::uint32_t height, std::uint8_t* rgba, bool wait);
    // Game thread. The towns the player has been in sight of and the marked places they have been to. Valid until the next call.
    std::uint32_t (*labels)(const FusionWorld_Label** out);
    // Newer still, all of the rest. Game thread. Like labels, with what it takes to travel there. Valid until the next call.
    std::uint32_t (*destinations)(const FusionWorld_Destination** out);
    // The map marker to hand to the game's own fast travel, and to ask its refusals about. Zero when the player has not
    // discovered the destination, or when this game takes no markers from us. Ask again for every trip.
    std::uint32_t (*destinationMarker)(std::uint64_t key);
    // For the latter case: moves the player there without the game's fast travel and lets `minutes` of game time pass.
    // Its refusals are the caller's. False when the player cannot be moved now.
    bool (*travel)(std::uint64_t key, float minutes);
};

inline constexpr const char* kFusionWorldApi = "FusionWorld";
