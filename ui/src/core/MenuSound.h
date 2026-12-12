#pragma once

namespace fusionui::core::menusound {
    // A screen's UI sound by the game's sound descriptor editor ID ("UIMenuFocus"), as FO4's menus play them
    // (UIUtils::PlayMenuSound). Engine-free: the DLL's host sets the player at start; previews and tests have none, so
    // Play does nothing there.
    using Player = void (*)(const char* editorId);
    void SetPlayer(Player player);
    void Play(const char* editorId);

    // Sound descriptors in Fallout4.esm (modkit esp search), as ExamineMenu.swf plays them.
    inline constexpr const char* kFocus = "UIMenuFocus";    // SNDR 03C759: a list's selection moved
    inline constexpr const char* kCancel = "UIMenuCancel";  // SNDR 03C752: back
}
