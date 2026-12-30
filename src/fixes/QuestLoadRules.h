#pragma once

#include <unordered_set>

namespace fusionfixes::questload {
    // The game's "add if missing" with a table for the search: same entries, same order. a_seen holds what a_list holds.
    template <class List, class Value>
    void AppendNew(List& a_list, const List& a_fresh, std::unordered_set<Value>& a_seen)
    {
        for (const auto& value : a_fresh)
            if (a_seen.insert(value).second)
                a_list.push_back(value);
    }
}
