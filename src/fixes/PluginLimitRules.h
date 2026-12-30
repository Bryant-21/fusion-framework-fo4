#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace fusionfixes::pluginlimit {
    // The game numbers full plugins with one byte: 00 to FD. FE belongs to the light plugins and FF means "not loaded".
    inline constexpr std::size_t kMaxFull = 254;
    // More names than this do not fit in the message.
    inline constexpr std::size_t kNamed = 12;

    constexpr std::size_t Surplus(std::size_t a_active) { return a_active > kMaxFull ? a_active - kMaxFull : 0; }

    // One line for each of the first kNamed plugins past the limit. a_name(i) is the i-th active full plugin in load order.
    template <class Name>
    std::string SurplusNames(std::size_t a_active, Name a_name)
    {
        std::string names;
        const auto named = Surplus(a_active) < kNamed ? Surplus(a_active) : kNamed;
        for (std::size_t i = 0; i < named; ++i)
            names.append(names.empty() ? "" : "\n").append(std::string_view{ a_name(kMaxFull + i) });
        if (Surplus(a_active) > named)
            names += "\n+ " + std::to_string(Surplus(a_active) - named);
        return names;
    }
}
