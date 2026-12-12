#pragma once
// Crafting components at an open workbench, for mods that charge them for something the engine has no recipe for (a
// condition mod's repair). Junk counts for what it scraps into, and every container the bench shares (linked
// workshops included) counts. What the junk yields beyond the price comes back as components.
// docs/components.md has an example.
#include <cstdint>
#include <memory>
#include <vector>

namespace RE {
class BGSComponent;
class WorkbenchMenuBase;
}

namespace fusionframework::components {
struct Cost {
    RE::BGSComponent* component{};
    std::uint32_t count{};
};

struct Line {
    RE::BGSComponent* component{};
    std::uint32_t need{};
    std::uint64_t have{};  // may count quest junk, which is never spent: `affordable` decides, not have >= need
};
struct Quote {
    std::vector<Line> lines;  // one per component, in the order asked; empty when the costs are invalid
    bool affordable{};
};

// QuoteCosts and Spend: game thread, with `menu` (any workbench: ExamineMenu, PowerArmorModMenu...) open.
// Costs for one component add up. No costs at all, a null component or a count of 0 is invalid.
Quote QuoteCosts(RE::WorkbenchMenuBase& menu, const std::vector<Cost>& costs);

enum class SpendResult {
    Spent,
    Missing,       // not enough components; nothing was taken
    Unavailable,   // invalid costs, or another Spend is running; nothing was taken
    RemoveFailed,  // the game refused to give up an item; what was taken was given back
    WriteFailed,   // `write` returned false; what was taken was given back
    Unbalanced,    // paid and written, but the components left are not what they should be (logged)
};
// Takes the components, then calls `write` once for the caller's own change. False gives everything back, with each
// item's extra data. `write` must not throw, and should check again that its target is still there: taking the
// player's junk can invalidate the bench's list.
using Write = bool (*)(void* context);
SpendResult Spend(RE::WorkbenchMenuBase& menu, const std::vector<Cost>& costs, Write write, void* context);

template <class F>
SpendResult Spend(RE::WorkbenchMenuBase& menu, const std::vector<Cost>& costs, F write)
{
    return Spend(menu, costs, [](void* context) -> bool { return (*static_cast<F*>(context))(); }, std::addressof(write));
}
}
