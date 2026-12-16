#pragma once
// Other mods' HUD elements (fusionui/HudElements.h) as Fusion HUD and its layout editor see them.
// Installed Fusion HUDs import these functions and read Element: add to them, never change them.
#include "core/HudLayout.h"
#include "fusionui/HudElements.h"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::core::hudelements {
    namespace hl = hudlayout;

    struct Element {
        FUSIONUI_HudElementId id{};
        std::string key;    // "<Mod>.<element>", its name in hudlayout::ExtLayout
        std::string label;  // in the player's language
        bool movable = true;
    };
    // The registered elements, in the order they were added. Any thread.
    std::vector<Element> List();
    // The element's box at its default place and size, in stage units.
    hl::Rect DefaultBox(FUSIONUI_HudElementId id, hl::Family family);
    // Draws the element's sample in the current window as `transform` places it and returns its box in display pixels.
    // Render thread.
    hl::Rect Preview(FUSIONUI_HudElementId id, hl::Family family, const hl::Transform& transform, float alpha);
    // The style and colour Fusion HUD draws its own pieces in, which place() then hands out. Without Fusion HUD it is the
    // style of FusionUI.toml and the player's HUD colour. Any thread.
    void SetLook(hl::Family family, std::uint32_t color);

    // The style place() answers in right now. Any thread.
    hl::Family CurrentFamily();
    // The element's key in hudlayout::ExtLayout; empty for an unknown id or one that only shows and hides. Any thread.
    std::string MovableKey(FUSIONUI_HudElementId id);

    // What the engine side answers. Previews and tests have none: the HUD is up and labels stay as they are, and
    // move() is refused.
    struct Engine {
        bool (*hudVisible)(){};
        std::string (*translate)(std::string_view key){};
        bool (*move)(FUSIONUI_HudElementId id){};
    };
    void Install(const Engine& engine);
    const FUSIONUI_HudElementsApi* Api();

    static_assert(FUSIONUI_HUD_STYLE_COUNT == hl::kFamilyCount &&
                  FUSIONUI_HUD_STYLE_FO4 == static_cast<int>(hl::Family::Fo4) &&
                  FUSIONUI_HUD_STYLE_FO3_FNV == static_cast<int>(hl::Family::Pipboy3000) &&
                  FUSIONUI_HUD_STYLE_SKYRIM == static_cast<int>(hl::Family::Skyrim) &&
                  FUSIONUI_HUD_STYLE_STARFIELD == static_cast<int>(hl::Family::Starfield) &&
                  FUSIONUI_HUD_STYLE_FO76_MINIMAL == static_cast<int>(hl::Family::Fo76Minimal));

    inline constexpr float kStageWidth = 1920, kStageHeight = 1080;

    // The stage point a box hangs on: the anchor point of the stage plus the box's offset.
    inline std::array<float, 2> AnchorPoint(const FUSIONUI_HudBox& box) {
        return {kStageWidth * static_cast<float>(box.anchor % 3) / 2 + box.x, kStageHeight * static_cast<float>(box.anchor / 3) / 2 + box.y};
    }
    // The box of `width` x `height` hanging on a point in the units of `scale`.
    inline hl::Rect HangOn(std::array<float, 2> point, const FUSIONUI_HudBox& box, float width, float height, float scale) {
        const float x = point[0] - width * scale * static_cast<float>(box.anchor % 3) / 2;
        const float y = point[1] - height * scale * static_cast<float>(box.anchor / 3) / 2;
        return {x, y, x + width * scale, y + height * scale};
    }
    struct Placed {
        hl::Rect box;     // display pixels
        float scale = 1;  // pixels per stage unit
    };
    // Placed as the HUD's own pieces are, so an element set beside one stays beside it at every aspect.
    inline Placed PlaceBox(const FUSIONUI_HudBox& box, float width, float height, const hl::Transform& transform, float displayWidth, float displayHeight) {
        const float base = hl::StageScale(displayWidth, displayHeight, kStageWidth, kStageHeight);
        const auto point = AnchorPoint(box);
        const float edgeX = hl::EdgeX(static_cast<int>(box.anchor % 3) - 1, displayWidth, kStageWidth * base);
        const float edgeY = hl::EdgeY(displayHeight - kStageHeight * base, point[1], kStageHeight);
        const auto placed = hl::Place(edgeX, edgeY, base, transform, point[0], point[1]);
        return {HangOn({placed.x + placed.scale * point[0], placed.y + placed.scale * point[1]}, box, width, height, placed.scale), placed.scale};
    }

    inline bool ValidBox(const FUSIONUI_HudBox& box) {
        return box.anchor <= FUSIONUI_HUD_ANCHOR_BOTTOM_RIGHT && std::isfinite(box.x) && std::isfinite(box.y) && std::isfinite(box.width) &&
               std::isfinite(box.height) && box.width > 0 && box.height > 0;
    }
}
