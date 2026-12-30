#pragma once

#include <algorithm>
#include <span>

namespace fusionfixes::pipboysort {
    // a_compare is the game's: above 0 when the first belongs after the second. True when anything had to move.
    template <class T, class Compare>
    bool Sort(std::span<T> a_items, Compare a_compare)
    {
        if (std::ranges::adjacent_find(a_items, [&](const T& a_left, const T& a_right) { return a_compare(a_left, a_right) > 0; }) == a_items.end())
            return false;
        std::stable_sort(a_items.begin(), a_items.end(), [&](const T& a_left, const T& a_right) { return a_compare(a_left, a_right) < 0; });
        return true;
    }
}
