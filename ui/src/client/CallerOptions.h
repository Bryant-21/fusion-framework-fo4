#pragma once
#include "fusionui/FusionUI.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <type_traits>

namespace fusionui::client {
    // ClientOptions as the FusionFramework 1.0.0 headers had it: it ended after drawsDuringLoad. Plugins built against
    // them call the two-argument Register export with a struct this long.
    inline constexpr std::size_t kClientOptionsV1Size = offsetof(ClientOptions, settingsReset);

    // The caller's options as far as its headers had them; the fields after that keep their defaults instead of
    // being read from whatever follows the caller's struct in its memory.
    inline ClientOptions CallerOptions(const ClientOptions& options, std::size_t size) {
        static_assert(std::is_trivially_copyable_v<ClientOptions> && std::is_standard_layout_v<ClientOptions>);
        ClientOptions copy;
        std::memcpy(&copy, &options, std::min(size, sizeof(copy)));
        // Legacy clients (built before the title and pause menus hid clients) still draw over them, as their own title or
        // pause rows may need to. opensAtTitle only lets a modal open at the title, so overlays alone get it.
        if (size <= offsetof(ClientOptions, showsOverPauseMenu)) {
            copy.showsOverPauseMenu = true;
            if (!copy.modal) copy.opensAtTitle = true;
        }
        return copy;
    }
}
