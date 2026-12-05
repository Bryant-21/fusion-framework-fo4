#pragma once
// Callbacks kept in ascending order, registered on the main thread and read from any thread.
#include <algorithm>
#include <cstdint>
#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

namespace fusionframework::detail {
template <class Callback>
class Ordered {
public:
    // Equal orders keep registration order.
    void Add(std::int32_t order, Callback callback)
    {
        const std::unique_lock lock(mutex_);
        const auto at = std::ranges::upper_bound(entries_, order, {}, &Entry::order);
        entries_.insert(at, Entry{order, callback});
    }

    bool Empty() const
    {
        const std::shared_lock lock(mutex_);
        return entries_.empty();
    }

    template <class Visit>
    void ForEach(Visit&& visit) const
    {
        const std::shared_lock lock(mutex_);
        for (const auto& entry : entries_) visit(entry.callback);
    }

private:
    struct Entry {
        std::int32_t order;
        Callback callback;
    };
    mutable std::shared_mutex mutex_;
    std::vector<Entry> entries_;
};
}
