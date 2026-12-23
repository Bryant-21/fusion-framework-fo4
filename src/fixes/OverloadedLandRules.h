#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

// TESObjectLAND::CreateGeometry sets the base weight to 255 minus every overlay's weight, but the landscape material
// binds only three overlays (SetLandscapeTextureSet rejects indices above 3) and the shader sums four weights without
// renormalising. Overlays past the third, and overlays whose LTEX has no texture set, keep their weight out of the sum,
// so where they dominate the ground renders black.
namespace fusionfixes::overloadedland {
    inline constexpr std::size_t kSlots = 12;
    inline constexpr std::size_t kVerts = 289;
    inline constexpr std::size_t kOverlayBudget = 3;

    using Weights = std::uint8_t[kVerts][kSlots];

    // a_lands[i] is overlay slot i's LTEX (nullptr = empty), a_sets[i] its texture set (nullptr = invalid).
    // Returns false, touching nothing, when the engine already draws the quadrant as authored. Otherwise
    // keeps the three heaviest overlays (duplicates of one texture set merged, overlays of the base set
    // folded into the base), spreads every dropped weight over the base and kept overlays in proportion,
    // and rewrites the slots and weights to hold only those.
    template <class Land>
    bool FitToBudget(std::array<Land*, kSlots>& a_lands, const std::array<const void*, kSlots>& a_sets,
        const void* a_baseSet, Weights& a_weights)
    {
        std::array<const void*, kSlots> groups{};
        std::array<Land*, kSlots> groupLand{};
        std::array<std::uint64_t, kSlots> groupTotal{};
        std::array<int, kSlots> groupOf{};
        std::size_t groupCount = 0;
        bool invalid = false;
        for (std::size_t i = 0; i < kSlots; ++i) {
            groupOf[i] = -1;
            if (!a_lands[i]) continue;
            if (!a_sets[i]) {
                invalid = true;
                continue;
            }
            if (a_baseSet && a_sets[i] == a_baseSet) continue;
            std::size_t g = 0;
            while (g < groupCount && groups[g] != a_sets[i]) ++g;
            if (g == groupCount) {
                groups[g] = a_sets[i];
                groupLand[g] = a_lands[i];
                ++groupCount;
            }
            groupOf[i] = static_cast<int>(g);
            for (std::size_t v = 0; v < kVerts; ++v) groupTotal[g] += a_weights[v][i];
        }
        if (groupCount <= kOverlayBudget && !invalid) return false;

        std::array<std::size_t, kSlots> order{};
        for (std::size_t g = 0; g < groupCount; ++g) order[g] = g;
        std::stable_sort(order.begin(), order.begin() + groupCount,
            [&](std::size_t a, std::size_t b) { return groupTotal[a] > groupTotal[b]; });
        const std::size_t kept = std::min(groupCount, kOverlayBudget);
        std::array<int, kSlots> keptSlot{};
        keptSlot.fill(-1);
        for (std::size_t k = 0; k < kept; ++k) keptSlot[order[k]] = static_cast<int>(k);

        for (std::size_t v = 0; v < kVerts; ++v) {
            auto& row = a_weights[v];
            int overlaySum = 0;
            std::array<int, kOverlayBudget> keptWeight{};
            for (std::size_t i = 0; i < kSlots; ++i) {
                if (!a_lands[i] || (a_sets[i] && a_sets[i] == a_baseSet)) continue;
                overlaySum += row[i];
                if (groupOf[i] >= 0 && keptSlot[groupOf[i]] >= 0) keptWeight[keptSlot[groupOf[i]]] += row[i];
            }
            const int base = std::max(0, 255 - overlaySum);
            int keptSum = 0;
            for (const int w : keptWeight) keptSum += w;
            const int total = base + keptSum;
            std::fill(std::begin(row), std::end(row), std::uint8_t{ 0 });
            // Rounded on the running sum so a vertex with no base still totals exactly 255.
            int running = 0;
            int written = 0;
            for (std::size_t k = 0; k < kept && total > 0; ++k) {
                running += keptWeight[k];
                const int target = (running * 255 + total / 2) / total;
                row[k] = static_cast<std::uint8_t>(target - written);
                written = target;
            }
        }
        for (std::size_t i = 0; i < kSlots; ++i) a_lands[i] = i < kept ? groupLand[order[i]] : nullptr;
        return true;
    }
}
