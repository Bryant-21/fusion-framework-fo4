#pragma once
// Callbacks kept in ascending order, registered on the main thread and read from any thread.
#include <algorithm>
#include <cstdint>
#include <memory>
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
        auto next = std::make_shared<std::vector<Entry>>(*entries_);
        const auto at = std::ranges::upper_bound(*next, order, {}, &Entry::order);
        next->insert(at, Entry{order, callback});
        entries_ = std::move(next);
    }

    bool Empty() const { return Snapshot()->empty(); }

    // Runs on a snapshot, outside the lock: a callback may add a callback (seen from the next pass on).
    template <class Visit>
    void ForEach(Visit&& visit) const
    {
        const auto entries = Snapshot();
        for (const auto& entry : *entries) visit(entry.callback);
    }

private:
    struct Entry {
        std::int32_t order;
        Callback callback;
    };
    std::shared_ptr<const std::vector<Entry>> Snapshot() const
    {
        const std::shared_lock lock(mutex_);
        return entries_;
    }
    mutable std::shared_mutex mutex_;
    std::shared_ptr<const std::vector<Entry>> entries_ = std::make_shared<const std::vector<Entry>>();
};
}
