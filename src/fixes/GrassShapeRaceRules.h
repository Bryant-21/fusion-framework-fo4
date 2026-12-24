#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace fusionfixes::grassrace {
// AddCellGrass keys every grass shape by grass type and the cell grid divided by 12 (truncating).
inline constexpr std::int32_t kCellsPerGroup = 12;
inline constexpr std::size_t kSlots = 64;

// Two groups sharing a slot only wait on each other more than they must.
inline std::size_t SlotOf(std::int32_t cellX, std::int32_t cellY)
{
    const auto groupX = static_cast<std::uint32_t>(cellX / kCellsPerGroup);
    const auto groupY = static_cast<std::uint32_t>(cellY / kCellsPerGroup);
    return (groupX * 73856093U ^ groupY * 19349663U) % kSlots;
}

// Grass builds in flight and removals running, per slot, plus the grid-shift removals put off. The caller holds
// one lock around every call.
template <class Cell>
class Book
{
public:
    struct Removal
    {
        Cell cell;
        std::size_t slot;
    };

    bool AddMustWait(std::size_t slot) const { return slots[slot].removing > 0; }

    // A cell built again before its put-off removal ran keeps its grass: the removal is dropped.
    void BeginAdd(Cell cell, std::size_t slot)
    {
        ++slots[slot].adds;
        std::erase_if(deferred, [&](const Removal& removal) { return removal.cell == cell; });
    }

    bool EndAdd(std::size_t slot) { return --slots[slot].adds == 0 && !deferred.empty(); }

    // Only a grid shift's removal is put off, and only while a build in its group may hold a shape the removal
    // would destroy. The caller passes deferrable=false for a cell with no grass: no later RemoveCellGrass would
    // drop it from the list before the cell is freed.
    bool Defer(Cell cell, std::size_t slot, bool deferrable)
    {
        if (!deferrable || slots[slot].adds == 0) return false;
        if (std::ranges::none_of(deferred, [&](const Removal& removal) { return removal.cell == cell; }))
            deferred.push_back({ cell, slot });
        return true;
    }

    void BeginRemoval(Cell cell, std::size_t slot)
    {
        std::erase_if(deferred, [&](const Removal& removal) { return removal.cell == cell; });
        ++slots[slot].removing;
    }

    void EndRemoval(std::size_t slot) { --slots[slot].removing; }

    std::optional<Removal> NextDrainable()
    {
        const auto ready = std::ranges::find_if(deferred, [&](const Removal& removal) { return slots[removal.slot].adds == 0; });
        if (ready == deferred.end()) return std::nullopt;
        const Removal removal = *ready;
        deferred.erase(ready);
        ++slots[removal.slot].removing;
        return removal;
    }

    std::size_t Deferred() const { return deferred.size(); }

private:
    struct Slot
    {
        int adds = 0;
        int removing = 0;
    };
    std::array<Slot, kSlots> slots{};
    std::vector<Removal> deferred;
};

// Runs at most `budget` put-off removals; true when the budget ran out and more may wait. The budget is checked before
// `next` because `next` takes the removal out of the book: one taken and not run would hold its slot forever.
template <class Next, class Run>
bool DrainSome(int budget, Next next, Run run)
{
    for (int done = 0; done < budget; ++done) {
        const auto removal = next();
        if (!removal) return false;
        run(*removal);
    }
    return true;
}

// The room a cell's list of grass groups needs before a build adds `fullGroups` to it. The groups of that list still
// queued count too: the main thread can append them between this and the engine's own check.
template <class Queue, class List>
std::uint32_t RoomForGroups(const Queue& queue, const List* list, std::uint32_t size, std::uint32_t fullGroups)
{
    auto room = size + fullGroups;
    for (const auto& entry : queue)
        if (entry.list == list) ++room;
    return room;
}
}
