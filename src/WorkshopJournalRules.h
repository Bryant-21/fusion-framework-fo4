#pragma once
// Engine-free bookkeeping of the workshop journal (fusionframework/WorkshopJournal.h), tested by
// fusionframework_workshop_tests.
#include "fusionframework/WorkshopJournal.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <vector>

namespace fusionframework::workshop::journal {
using Action = std::vector<Change>;

// A drop where it was picked up, as a cancelled move reports, is no change.
inline bool SamePlace(const Transform& a, const Transform& b)
{
    for (int i = 0; i < 3; ++i)
        if (std::abs(a.position[i] - b.position[i]) > 0.01F || std::abs(a.angle[i] - b.angle[i]) > 0.0001F) return false;
    return true;
}

// One change per object: what the action did to it from start to end.
inline Action Collapse(const Action& changes)
{
    Action result;
    for (const auto& change : changes) {
        const auto found = std::ranges::find(result, change.ref, &Change::ref);
        if (found == result.end()) {
            result.push_back(change);
            continue;
        }
        auto& merged = *found;
        if (merged.kind == Kind::Removed) continue;  // the engine reports some removals twice
        if (change.kind == Kind::Moved) merged.after = change.after;
        else if (change.kind == Kind::Removed) {
            if (merged.kind == Kind::Placed) merged.ref = 0;  // built and taken away again: nothing happened
            else merged.kind = Kind::Removed, merged.after = {};
        }
    }
    std::erase_if(result, [](const Change& change) {
        return !change.ref || (change.kind == Kind::Moved && SamePlace(change.before, change.after));
    });
    return result;
}

enum class Step : std::uint8_t { Move, Scrap, Place, WorldScrap };
struct Op {
    Step step{};
    std::uint32_t ref{};  // Move, Scrap; for Place, the ref the new object stands in for
    std::uint32_t object{};
    Transform at;
};
struct Plan {
    std::vector<Op> ops;
    std::uint32_t lostWires{};
};

// Undo walks the action backwards: a build is scrapped (its cost comes back), a move goes back, and a removed object is
// placed again where it stood (its cost is charged again).
inline Plan UndoPlan(const Action& action)
{
    Plan plan;
    for (auto change = action.rbegin(); change != action.rend(); ++change) {
        switch (change->kind) {
        case Kind::WorldScrap: plan.ops.push_back({Step::WorldScrap, change->ref}); break;
        case Kind::Placed: plan.ops.push_back({Step::Scrap, change->ref, change->object, {}}); break;
        case Kind::Moved: plan.ops.push_back({Step::Move, change->ref, change->object, change->before}); break;
        case Kind::Removed:
            if (change->wire) ++plan.lostWires;
            else plan.ops.push_back({Step::Place, change->ref, change->object, change->before});
            break;
        }
    }
    return plan;
}

inline Plan RedoPlan(const Action& action)
{
    Plan plan;
    for (const auto& change : action) {
        switch (change.kind) {
        case Kind::WorldScrap: plan.ops.push_back({Step::WorldScrap, change.ref}); break;
        case Kind::Placed:
            if (change.wire) ++plan.lostWires;
            else plan.ops.push_back({Step::Place, change.ref, change.object, change.after});
            break;
        case Kind::Moved: plan.ops.push_back({Step::Move, change.ref, change.object, change.after}); break;
        case Kind::Removed: plan.ops.push_back({Step::Scrap, change.ref, change.object, {}}); break;
        }
    }
    return plan;
}

// A wire that can't come back is dropped from the action, so the action stays true to what is in the world.
inline void DropWires(Action& action, bool undo)
{
    std::erase_if(action, [&](const Change& change) { return change.wire && change.kind == (undo ? Kind::Removed : Kind::Placed); });
}

inline void Remap(Action& action, std::uint32_t from, std::uint32_t to)
{
    for (auto& change : action)
        if (change.ref == from) change.ref = to;
}

class History {
public:
    explicit History(std::size_t limit = 100) : limit_(limit) {}

    void SetLimit(std::size_t limit)
    {
        limit_ = limit;
        Trim(undo_);
        Trim(redo_);
    }

    // A new action ends the redo line. False when it changed nothing.
    bool Record(const Action& changes)
    {
        auto action = Collapse(changes);
        if (action.empty() || !limit_) return false;
        undo_.push_back(std::move(action));
        redo_.clear();
        Trim(undo_);
        return true;
    }

    std::optional<Action> TakeUndo() { return Take(undo_); }
    std::optional<Action> TakeRedo() { return Take(redo_); }
    void PushUndo(Action action) { Push(undo_, std::move(action)); }
    void PushRedo(Action action) { Push(redo_, std::move(action)); }

    // A placed-again object has a new reference; every entry naming the old one follows it.
    void Remap(std::uint32_t from, std::uint32_t to)
    {
        for (auto* stack : {&undo_, &redo_})
            for (auto& action : *stack) journal::Remap(action, from, to);
    }

    std::size_t UndoCount() const { return undo_.size(); }
    std::size_t RedoCount() const { return redo_.size(); }

private:
    static std::optional<Action> Take(std::deque<Action>& stack)
    {
        if (stack.empty()) return std::nullopt;
        auto action = std::move(stack.back());
        stack.pop_back();
        return action;
    }
    void Push(std::deque<Action>& stack, Action action)
    {
        if (action.empty() || !limit_) return;
        stack.push_back(std::move(action));
        Trim(stack);
    }
    void Trim(std::deque<Action>& stack) const
    {
        while (stack.size() > limit_) stack.pop_front();
    }

    std::size_t limit_;
    std::deque<Action> undo_, redo_;
};
}
