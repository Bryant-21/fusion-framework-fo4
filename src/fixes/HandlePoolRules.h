#pragma once

#include <algorithm>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fusionfixes::handlepool {
    // A handle has 21 index bits, so the table never grows past this.
    inline constexpr std::uint32_t kPoolSize = 0x200000;
    inline constexpr std::uint32_t kInUse = 1u << 26;
    // The object's own word: 10 bits reference count, the "has a handle" bit, 21 bits index.
    inline constexpr std::uint32_t kCountMask = 0x3FF;
    inline constexpr std::uint32_t kHasHandle = 0x400;
    inline constexpr std::uint32_t kIndexShift = 11;
    // Half of the 1,023 the count can hold: far above normal play, early enough to save and quit.
    inline constexpr std::uint32_t kPlayerCountWarn = 512;

    struct Entry {
        // Free: the next free index in bits 0-20. Always: age in bits 21-25.
        std::uint32_t bits;
        std::uint32_t pad;
        const std::uint8_t* object;
    };
    static_assert(sizeof(Entry) == 16);

    inline std::uint32_t CountInUse(std::span<const Entry> a_entries)
    {
        return static_cast<std::uint32_t>(std::ranges::count_if(a_entries, [](const Entry& e) { return (e.bits & kInUse) != 0; }));
    }

    inline int Percent(std::uint32_t a_used)
    {
        return static_cast<int>(std::uint64_t{ a_used } * 100 / kPoolSize);
    }

    // Whether an object that has a handle finds itself in the table through the game's own packing. Another packing
    // (Addictol's bRefExtended: 8 bits count, 23 bits index) leads somewhere else.
    inline bool OwnLayout(const Entry* a_table, std::uint32_t a_word, const std::uint8_t* a_object)
    {
        if (!a_table || !(a_word & kHasHandle))
            return false;
        const auto& entry = a_table[a_word >> kIndexShift];
        return (entry.bits & kInUse) && entry.object == a_object;
    }

    // Fires once per climb past the line, and again only after a fall below the second, lower one.
    struct WarnOnce {
        bool warned = false;

        bool Check(std::uint32_t a_value, std::uint32_t a_line, std::uint32_t a_rearmBelow)
        {
            if (a_value < a_rearmBelow)
                warned = false;
            if (a_value < a_line || warned)
                return false;
            return warned = true;
        }
    };

    struct PluginUse {
        std::string name;
        bool master = false;
        std::uint32_t objects = 0;
    };

    // The plugins worth naming, the largest first.
    inline std::vector<PluginUse> Largest(std::vector<PluginUse> a_plugins)
    {
        std::erase_if(a_plugins, [](const PluginUse& p) { return p.objects < 1000; });
        std::ranges::sort(a_plugins, [](const PluginUse& a, const PluginUse& b) { return a.objects != b.objects ? a.objects > b.objects : a.name < b.name; });
        if (a_plugins.size() > 15)
            a_plugins.resize(15);
        return a_plugins;
    }
}
