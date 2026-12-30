#pragma once
// Combines the still objects of cells whose own merged scenery (precombines) is missing or broken, so that they are drawn
// with fewer calls. FusionFramework.dll holds the one combiner; it rests until a mod asks for it. Main thread.
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace RE { class NiAVObject; class NiBound; class TESObjectCELL; class TESObjectREFR; }

namespace fusionframework::scenery::combiner {
// What a mod wants combined. Everything any mod wants is done.
struct Wish
{
    bool cells = false;        // cells without valid merged scenery of the game; cells that have it are left alone
    bool everywhere = false;   // with `cells`: also cells whose merged scenery the mod told the game not to use
    bool settlements = false;  // what the player built from still pieces, except while a workshop is open
    // Also detailed models, buildings that have a distant version, and still furniture, containers and activators.
    bool more = false;
    bool decals = false;       // also dirt, cracks and signs that lie on walls and floors
    bool rest = false;         // the game stops checking the originals for visibility each frame
    bool operator==(const Wish&) const = default;
};
// Replaces what `mod` wanted before; the same wish again costs nothing. A change combines the loaded cells anew.
void Want(std::string_view mod, const Wish& wish);

// What a mod that knows more about the loaded world adds. Every member may be null.
struct Host
{
    // Whether the cell stays loaded long enough to be worth the work.
    bool (*staying)(RE::TESObjectCELL& cell) = nullptr;
    // A store for finished meshes: `read` fills all of `size` bytes or returns false.
    bool (*read)(const char* name, std::uint8_t* bytes, std::size_t size) = nullptr;
    void (*write)(const char* name, const std::uint8_t* bytes, std::size_t size) = nullptr;
    void (*settlementsChanged)() = nullptr;
    // A combined object of the cell was moved or switched off without an event.
    void (*changed)(RE::TESObjectCELL* cell) = nullptr;
};
void Attach(const Host& host);

// A combined object entered (`shown`) or is about to leave the scene, for a mod that draws from its own list of the scene.
// `digest` is what the Digest made of the group, null without one.
using Listener = void (*)(const void* group, RE::NiAVObject* node, std::uint32_t cell, bool shown,
    const std::shared_ptr<const void>& digest);
void Listen(Listener listener);
// Tells `listener` about everything combined right now.
void Replay(Listener listener);

// The triangles of one combined object nothing shows through, in the world. A detailed model gives its coarsest level.
struct Solid
{
    std::span<const std::array<float, 3>> points;
    std::span<const std::uint16_t> indices;
};
// Called on a worker thread for each finished group; the result stays with the group and goes to the Listener.
using Digest = std::shared_ptr<const void> (*)(std::span<const Solid> solids);
void Digests(Digest digest);

// Whether the object is a built piece that is combined with others, or would be.
bool SettlementStatic(RE::TESObjectREFR* ref);
// New scenery stands in this cell.
void Look(RE::TESObjectCELL* cell);
// Shows every original again and drops unfinished work. Loaded cells are combined anew from the next frame on.
void RevertAll();
void GatherBounds(std::vector<RE::NiBound>& bounds);

struct Stats
{
    std::uint32_t cells = 0;
    std::uint32_t groups = 0;
    std::uint32_t cacheHits = 0;
    std::uint32_t builds = 0;
    std::uint32_t settlementPieces = 0;
    std::uint32_t sourceShapes = 0;
    std::uint32_t combinedShapes = 0;
    std::uint32_t restedReferences = 0;
    std::uint32_t jobsInFlight = 0;
    std::uint32_t readyToPublish = 0;
    std::uint64_t reverted = 0;
    std::uint64_t skippedReferences = 0;
};
void FillStats(Stats& stats) noexcept;

// What there is to draw in the cells with combined groups.
struct Pieces
{
    std::uint32_t loose = 0;
    std::uint32_t merged = 0;
};
// Walks every reference of those cells: for a command, not for each frame.
[[nodiscard]] Pieces CountPieces();
}
