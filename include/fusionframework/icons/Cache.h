#pragma once
#include "fusionframework/icons/Raster.h"
#include <list>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace fusionframework::icons {
class IconCache {
public:
    explicit IconCache(std::size_t capacity = 64) : capacity(capacity) {}
    // The index views keys stored in the list nodes: a copy would point into the source's nodes.
    IconCache(const IconCache&) = delete;
    IconCache& operator=(const IconCache&) = delete;
    IconCache(IconCache&&) = default;
    IconCache& operator=(IconCache&&) = default;

    const Icon* Find(std::string_view key)
    {
        const auto found = index.find(key);
        if (found == index.end()) return nullptr;
        entries.splice(entries.begin(), entries, found->second);
        return &found->second->second;
    }

    void Insert(std::string key, Icon icon)
    {
        if (Find(key)) {
            entries.front().second = std::move(icon);
            return;
        }
        entries.emplace_front(std::move(key), std::move(icon));
        index.emplace(entries.front().first, entries.begin());
        if (entries.size() > capacity) {
            index.erase(entries.back().first);
            entries.pop_back();
        }
    }

private:
    using Entries = std::list<std::pair<std::string, Icon>>;
    std::size_t capacity;
    Entries entries;
    std::unordered_map<std::string_view, Entries::iterator> index;
};
}
