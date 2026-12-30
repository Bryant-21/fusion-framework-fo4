#pragma once

#include <algorithm>
#include <span>
#include <vector>

namespace fusionfixes::worneffects {
    // An enchantment and the worn item it comes from.
    struct Enchantment {
        const void* enchantment;
        const void* item;

        friend bool operator==(const Enchantment&, const Enchantment&) = default;
    };

    struct ActiveEffect {
        Enchantment from;
        bool ended;  // still listed until the actor's next update
    };

    // Each enchantment none of whose effects still runs, once. One that runs in part is left alone: the game can only cast an
    // enchantment whole, so the part that runs would double.
    inline std::vector<Enchantment> Missing(std::span<const Enchantment> a_worn, std::span<const ActiveEffect> a_active)
    {
        std::vector<Enchantment> missing;
        for (const auto& worn : a_worn) {
            const bool runs = std::ranges::any_of(a_active, [&](const ActiveEffect& a_effect) { return !a_effect.ended && a_effect.from == worn; });
            if (!runs && std::ranges::find(missing, worn) == missing.end())
                missing.push_back(worn);
        }
        return missing;
    }
}
