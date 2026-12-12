#pragma once
#include "fusionframework/Components.h"

#include <algorithm>
#include <limits>

namespace fusionframework::components {
// One entry per component, in first-seen order; empty when a cost is invalid or a total is past the engine's signed count.
inline std::vector<Cost> MergeCosts(const std::vector<Cost>& costs)
{
    constexpr std::uint32_t kMost = std::numeric_limits<std::int32_t>::max();
    std::vector<Cost> totals;
    for (const auto& cost : costs) {
        if (!cost.component || !cost.count || cost.count > kMost) return {};
        const auto found = std::ranges::find(totals, cost.component, &Cost::component);
        if (found == totals.end()) totals.push_back(cost);
        else if (found->count > kMost - cost.count) return {};
        else found->count += cost.count;
    }
    return totals;
}
}
