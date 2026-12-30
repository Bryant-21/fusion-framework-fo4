#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <vector>

namespace fusionfixes::pathandpower {
// REFR, ACHR and the placed projectile and hazard kinds behind them: every record that is an object in the world.
constexpr bool IsPlacedObject(std::uint8_t a_kind)
{
    return a_kind >= 0x40 && a_kind <= 0x49;
}

constexpr bool ListIsMissing(std::uint32_t a_count, const void* a_list)
{
    return a_count != 0 && !a_list;
}

// A place whose exit flag is set reaches its neighbour over an open edge; without it the game looks for a portal, by the
// neighbour's navmesh info.
constexpr bool NeedsNeighbour(std::uint8_t a_clientData)
{
    return (a_clientData & 2) == 0;
}

template <class Place, class HasInfo, class Resolve>
bool Known(Place& a_place, HasInfo a_hasInfo, Resolve a_resolve)
{
    if (a_hasInfo(a_place))
        return true;
    a_resolve(a_place);
    return a_hasInfo(a_place);
}

// Keeps the order; a_drop releases what leaves. Returns the new count.
template <class T, class Keep, class Drop>
std::uint32_t Filter(T* a_items, std::uint32_t a_count, Keep a_keep, Drop a_drop)
{
    std::uint32_t kept = 0;
    for (std::uint32_t i = 0; i < a_count; ++i) {
        if (a_keep(a_items[i]))
            a_items[kept++] = a_items[i];
        else
            a_drop(a_items[i]);
    }
    return kept;
}

// One log line per cause, and not more than kMost causes.
class Reported
{
public:
    static constexpr std::size_t kMost = 32;

    bool First(std::uint32_t a_cause)
    {
        std::scoped_lock lock(m_lock);
        if (m_seen.size() >= kMost || std::ranges::find(m_seen, a_cause) != m_seen.end())
            return false;
        m_seen.push_back(a_cause);
        return true;
    }

private:
    std::mutex m_lock;
    std::vector<std::uint32_t> m_seen;
};
}
