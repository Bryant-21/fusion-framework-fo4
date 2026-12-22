#pragma once
#include <imgui.h>
#include "core/PhotoModeModel.h"
#include "fusionui/Abi.h"

#include <array>
#include <cstdint>
#include <string>

namespace fusionui::screens {
    // A frame or texture image, drawn at its pixel size centred on the 1920 x 1080 stage. `topmost` textures cover the frame unless the frame is topmost too.
    struct PhotoOverlay {
        ImTextureID texture{};
        float width = 0.0F, height = 0.0F;
        bool topmost = false;
    };

    struct PhotoModeView {
        core::photo::Model model;
        PhotoOverlay frame, texture;
        // TAKE SNAPSHOT, TOGGLE MENU, RESET, EXIT (keys Space / T / R / Tab, pad A / X / Y / B).
        std::array<std::string, 4> hints{"TAKE SNAPSHOT", "TOGGLE MENU", "RESET", "EXIT"};
    };

    // Tab icon keys in panel order.
    inline constexpr std::array<const char*, core::photo::kPanelCount> kPhotoTabIcons{
        "photo.tab.lens", "photo.tab.player", "photo.tab.cinematic", "photo.tab.filters", "photo.tab.overlay"};

    // The keys the TAKE SNAPSHOT, TOGGLE MENU and RESET hints show, for a mod whose keys the player rebinds. `keyboard` is
    // the key's name ("Space"); `pad` a FUSIONUI_PAD_* glyph (a chord as common::IsPadGlyph takes it), or kNoPad for none.
    // EXIT stays Tab / B.
    struct PhotoModeKeys {
        struct Key {
            std::string keyboard;
            std::uint32_t pad;
        };
        Key capture{"Space", FUSIONUI_PAD_A}, togglePanel{"T", FUSIONUI_PAD_X}, reset{"R", FUSIONUI_PAD_Y};
    };

    // Draws the default keys (Space / T / R, A / X / Y).
    void PhotoMode(const PhotoModeView& view);
    void PhotoMode(const PhotoModeView& view, const PhotoModeKeys& keys);
}
