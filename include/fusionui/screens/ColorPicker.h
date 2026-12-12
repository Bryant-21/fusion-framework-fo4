#pragma once
#include "core/ColorPicker.h"
#include "fusionui/fo4/Style.h"

#include <span>

namespace fusionui::screens {
    using ColorPickerState = core::colorpicker::State;
    using ColorPickerBox = core::colorpicker::Box;

    // A color wheel with HSV, RGB and hex values, the new and the current color and the caller's swatches (0x00BBGGRR), in the
    // current style. Draws inside fo4::BeginMenu into `box`, in 720-line units; the caller draws the panel round it, its title
    // and the hints, and closes it. True when the color changed: read state.Color(). While state.Editing(), the keys are the
    // text field's: leave nav.cancel alone.
    bool ColorPicker(ColorPickerState& state, const ColorPickerBox& box, std::span<const std::uint32_t> swatches, const fo4::Nav& nav,
                     bool interactive = true);

    // The picker in a popup ImGui::OpenPopup(id) opened, at `place`, with the preset colors before the caller's swatches; `scale` is the size of a 720-line unit in pixels.
    bool ColorPopup(const char* id, ColorPickerState& state, std::span<const std::uint32_t> swatches, ImVec2 place, float scale);
    // A button in `color` (0x00BBGGRR) with its hex beside it, which opens that popup. True when it changed this frame; a drag
    // changes it every frame, so save once the mouse is up.
    bool ColorSwatch(const char* id, std::uint32_t& color, std::span<const std::uint32_t> swatches, float scale);
}
