#pragma once
#include "fusionui/FusionUI.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace fusionui::client {
    // How long ClientOptions was in the headers before Register took a size (FusionFramework 1.0.0): it ended after
    // drawsDuringLoad. Plugins built against them call the two-argument Register export with a struct this long.
    inline constexpr std::size_t kClientOptionsV1Size = offsetof(ClientOptions, settingsReset);

    // The caller's options as far as its headers had them; the fields after that keep their defaults instead of
    // being read from whatever follows the caller's struct in its memory.
    inline ClientOptions CallerOptions(const ClientOptions& options, std::size_t size) {
        static_assert(std::is_trivially_copyable_v<ClientOptions> && std::is_standard_layout_v<ClientOptions>);
        ClientOptions copy;
        std::memcpy(&copy, &options, std::min(size, sizeof(copy)));
        return copy;
    }
}
