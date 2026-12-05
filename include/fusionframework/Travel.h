#pragma once
// Travel between worldspaces through load doors. A hub (the Commonwealth vertibird) lists the load doors near it, or
// the doors it names, that lead to another worldspace, one message-box button per worldspace. The pure part below has no engine types
// (doctested).
#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace fusionframework::travel {
struct Destination {
    std::size_t door;   // index into the caller's door list
    const void* world;  // the worldspace the door leads to
    std::string label;
};

// Sorted by label, one row per worldspace (the first door found for it).
inline std::vector<Destination> Unique(std::vector<Destination> found)
{
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) {
        return a.label != b.label ? a.label < b.label : a.world < b.world;
    });
    std::vector<Destination> rows;
    for (auto& row : found)
        if (std::none_of(rows.begin(), rows.end(), [&](const auto& kept) { return kept.world == row.world; }))
            rows.push_back(std::move(row));
    return rows;
}

bool RegisterPapyrus();
}
