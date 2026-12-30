#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>

namespace fusionfixes::pluginlists {
    using File = const void*;

    // The game's own layout. Its array holds one list for every combination of plugins that some record has.
    struct List {
        const File* files;
        std::uint32_t count;
    };
    static_assert(sizeof(List) == 0x10);

    struct Found {
        const List* list;
        std::uint32_t position;  // in the game's array, which it searches from 0
    };

    // Follows the game's array, which only grows at its end. The first of two equal lists wins, as in the game's search.
    class Table {
    public:
        // The list of `a_files`, with `a_added` after them if it is not null.
        std::optional<Found> Find(std::span<const List* const> a_all, std::span<const File> a_files, File a_added = nullptr)
        {
            if (a_all.size() < _known) {
                _known = 0;
                _lists.clear();
            }
            const auto hash = Hash(a_files, a_added);
            if (const auto found = Lookup(hash, a_files, a_added))
                return found;
            for (; _known < a_all.size(); ++_known) {
                const auto* list = a_all[_known];
                if (!list)
                    continue;
                const std::span files{ list->files, list->count };
                if (const auto own = Hash(files, nullptr); !Lookup(own, files, nullptr))
                    _lists.emplace(own, Found{ list, static_cast<std::uint32_t>(_known) });
            }
            return Lookup(hash, a_files, a_added);
        }

        std::size_t Size() const { return _lists.size(); }

    private:
        static std::uint64_t Mix(std::uint64_t a_hash, File a_file)
        {
            a_hash = (a_hash ^ reinterpret_cast<std::uintptr_t>(a_file)) * 0x9E3779B97F4A7C15;
            return a_hash ^ (a_hash >> 32);
        }

        static std::uint64_t Hash(std::span<const File> a_files, File a_added)
        {
            std::uint64_t hash = 0;
            for (const auto file : a_files)
                hash = Mix(hash, file);
            return a_added ? Mix(hash, a_added) : hash;
        }

        std::optional<Found> Lookup(std::uint64_t a_hash, std::span<const File> a_files, File a_added) const
        {
            const auto count = a_files.size() + (a_added ? 1 : 0);
            for (auto [entry, end] = _lists.equal_range(a_hash); entry != end; ++entry) {
                const auto& list = *entry->second.list;
                if (list.count != count || (a_added && list.files[count - 1] != a_added))
                    continue;
                std::size_t i = 0;
                while (i < a_files.size() && list.files[i] == a_files[i])
                    ++i;
                if (i == a_files.size())
                    return entry->second;
            }
            return std::nullopt;
        }

        std::unordered_multimap<std::uint64_t, Found> _lists;
        std::size_t _known = 0;
    };
}
