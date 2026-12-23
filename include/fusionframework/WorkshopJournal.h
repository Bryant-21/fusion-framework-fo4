#pragma once
// What the player built, moved, rotated, scrapped or stored in workshop mode, per settlement and newest last, with undo
// and redo. Nothing is recorded until a mod calls SetLimit; the history lasts until the game is loaded again.
//
// Undo and redo move and scrap objects themselves. Bringing back a scrapped or stored object is a new placement,
// which charges its cost again (a stored copy is used first): that is the placer's work, registered by the mod that
// owns the build menu. Without a placer, an action that needs one is refused.
#include <cstdint>

namespace fusionframework::workshop::journal {
struct Transform {
    float position[3]{};
    float angle[3]{};
    bool operator==(const Transform&) const = default;
};

enum class Kind : std::uint8_t { Placed, Moved, Removed, WorldScrap };

// FusionFramework_GetWorldScrapV1. World objects keep their reference and never go through paid placement.
struct WorldScrap {
    using Replay = bool (*)(std::uint32_t ref, bool undo);
    bool (*record)(std::uint32_t workshop, std::uint32_t ref, Replay replay);
    bool (*restore)(std::uint32_t ref, const char* owner);
};

// FusionFramework_GetWorkshopSceneryV1, game thread only. HUD owns the control while leased, and there is nothing to pick
// while it is not on its Modify page.
// A press carries the displayed ID back to the picker, which checks the current hit before confirming.
struct Scenery {
    std::uint32_t ref{};
    void (*confirm)(std::uint32_t){};
    bool leased{};
    char label[128]{};
    bool building{};  // in what used to be padding: older plugins leave it false

    bool Request(std::uint32_t shown) const
    {
        if (!shown || shown != ref || !confirm) return false;
        confirm(shown);
        return true;
    }
};

struct Change {
    Kind kind{};
    std::uint32_t ref{};
    std::uint32_t object{};  // the base form
    Transform before, after;  // before is unset for Placed, after for Removed
    bool wire{};  // a power wire: it can be scrapped but never placed again
};

struct Piece {
    std::uint32_t object{};
    Transform at;
};

struct Report {
    bool ok{};
    std::uint32_t changes{};  // changes applied
    std::uint32_t lostWires{};  // wires that could not be placed again
    std::uint32_t missing{};  // objects already gone or no longer part of the settlement
    char reason[128]{};  // on failure, for the log
};

// Main thread, during the placement. `refs` follow the order of the pieces; 0 marks a piece that can't be built any more
// (no recipe), which stays gone and is counted as missing.
using PlaceDone = void (*)(bool ok, const std::uint32_t* refs, std::uint32_t count, const char* reason);
// Places every piece at its transform through the workshop's own placement, all or nothing, and calls `done` exactly
// once (at once when it can't start).
using Placer = void (*)(const Piece* pieces, std::uint32_t count, PlaceDone done);
using Finished = void (*)(const Report& report);
// Each change as it happens in the open settlement, undo and redo included.
using Listener = void (*)(std::uint32_t workshop, const Change& change);

enum class Status : std::uint8_t { Started, Nothing, Busy, Unavailable };

// Main thread, kGameDataReady or later. How many actions each settlement keeps; 0 stops recording and forgets them. A
// change takes effect the next time workshop mode opens.
void SetLimit(std::uint32_t actions);
void SetPlacer(Placer placer);
void Listen(Listener listener);

// Changes between Begin and End form one action (a blueprint, a replacement); nested pairs join the outer one. Without
// them, the changes of one engine call (a group move) form an action.
void BeginAction();
void EndAction();

// Main thread, in workshop mode. `finished` runs once the action is applied or refused, possibly before the return.
Status Undo(Finished finished);
Status Redo(Finished finished);
std::uint32_t UndoCount();
std::uint32_t RedoCount();
// An undo or redo is placing objects.
bool Busy();
}
