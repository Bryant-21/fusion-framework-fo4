#pragma once
#include "fusionui/Texture.h"

#include <cstdint>

struct ID3D11Device;

// The controller button art in AssetDir()/pads (Zacksly's Xbox set, Arks' PS4 set), shared by every client on the
// render thread.
namespace fusionui::common::padart {
    // Loads both sets into `device` once; cheap afterwards.
    void Load(ID3D11Device* device);
    void ReleaseDeviceObjects();
    // The art for a FUSIONUI_PAD_* button, or nullptr while it is not loaded. width/height are the ink's; the texture
    // itself is padded around it (core::padglyph::PaddedExtent / PadOffset).
    const Texture* Find(std::uint32_t button, bool playstation, bool hud = false);
    // The PlayStation art's light parts as a white mask, drawn tinted over Find(button, true, true) in HUD colour.
    const Texture* HudLight(std::uint32_t button);
    // The set's face-button height in texels (its canvas scale), 0 while not loaded.
    float FaceHeight(bool playstation);
    // The set's white controller outline (pads/<set>/controller.png) drawn into [min, max], tinted; false while not loaded.
    bool DrawControllerOutline(ImDrawList* list, ImVec2 min, ImVec2 max, ImU32 tint, bool playstation);
}
