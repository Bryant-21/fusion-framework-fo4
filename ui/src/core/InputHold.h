#pragma once
#include <cstdint>

namespace fusionui::core {
    // A held modal marks the game's input disabled, which only hides it from user events: a game menu under the modal
    // (the title menu, the Pip-Boy) still reads the raw buttons and sticks, so there the input must be stopped too.
    // `pausingMenus` is UI::menuMode, which counts FusionUI's own pausing stub menu when it is open; a workbench's menu
    // takes keys without pausing, so it never counts there. With no game menu up, the input is only disabled, so the
    // player's controls still see the releases of keys held across the modal.
    constexpr bool StopsHeldInput(bool atTitle, std::uint32_t pausingMenus, bool ownStubPauses, bool atWorkbench) {
        return atTitle || atWorkbench || pausingMenus > (ownStubPauses ? 1u : 0u);
    }
}
