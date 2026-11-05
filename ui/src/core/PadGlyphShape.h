#pragma once
#include "fusionui/Abi.h"

#include <algorithm>
#include <cstdint>
#include <string_view>

namespace fusionui::core::padglyph {
    // FO4's Controller_Buttons font: face buttons and sticks are circles, bumpers stadiums, triggers tabs
    // rounded on top; the rest (View, Menu, D-pad) a rounded box.
    enum class Shape : std::uint8_t { Circle, Bumper, Trigger, Box };

    constexpr Shape ShapeOf(std::uint32_t button) {
        switch (button) {
        case FUSIONUI_PAD_A: case FUSIONUI_PAD_B: case FUSIONUI_PAD_X: case FUSIONUI_PAD_Y:
        case FUSIONUI_PAD_LS: case FUSIONUI_PAD_RS: return Shape::Circle;
        case FUSIONUI_PAD_LB: case FUSIONUI_PAD_RB: return Shape::Bumper;
        case FUSIONUI_PAD_LT: case FUSIONUI_PAD_RT: return Shape::Trigger;
        default: return Shape::Box;
        }
    }

    // Every glyph is 2r tall; its name is drawn at kTextEm * r, which puts a letter at about the stock glyph's
    // cap height (the stock bar's letters stand as tall as its labels' capitals).
    inline constexpr float kTextEm = 1.7F;

    constexpr float Width(Shape shape, float r, float textWidth) {
        return shape == Shape::Circle ? 2.0F * r : std::max(2.6F * r, textWidth + r);
    }

    // A two-letter name (LS, RS, L3) shrinks to fit inside its circle.
    constexpr float TextScale(Shape shape, float r, float textWidth) {
        const float room = 1.45F * r;
        return shape == Shape::Circle && textWidth > room ? room / textWidth : 1.0F;
    }

    constexpr float Rounding(Shape shape, float r) {
        return shape == Shape::Bumper ? r : shape == Shape::Trigger ? 0.9F * r : 0.35F * r;
    }

    constexpr float Stroke(float r) { return std::max(1.5F, 0.14F * r); }

    // assets/pads/<xbox|playstation>/<name>.png: the shipped button art, cropped to its ink.
    constexpr std::string_view ArtName(std::uint32_t button) {
        constexpr std::string_view kNames[]{"a", "b", "x", "y", "lb", "rb", "lt", "rt", "back", "start", "ls", "rs",
                                            "dpad_up", "dpad_down", "dpad_left", "dpad_right"};
        return button < std::size(kNames) ? kNames[button] : std::string_view{};
    }

    // The PNGs are cropped to their ink, so their anti-aliased edge sat on the quad's edge and the rasteriser cut it
    // off. They load inside transparent padding of at least kArtBleed texels a side (a texel still at mip 4, about
    // the smallest a hint glyph samples), rounded up to a multiple of 32 so the first five mips halve without
    // dropping an odd last row.
    inline constexpr int kArtBleed = 16;
    constexpr int PaddedExtent(int ink) { return (ink + 2 * kArtBleed + 31) / 32 * 32; }
    constexpr int PadOffset(int ink) { return (PaddedExtent(ink) - ink) / 2; }

    // In HUD-colour mode the PlayStation art's light parts (outline, symbol, letters) take the HUD colour and its grey
    // body keeps its own: a luminance ramp from mid grey to near white, so the body (at most 0.36) never tints.
    constexpr float LightShare(float luminance) {
        const float t = std::clamp((luminance - 0.5F) / 0.35F, 0.0F, 1.0F);
        return t * t * (3.0F - 2.0F * t);
    }

    struct Size { float width, height; };
    // A pack's art shares one canvas scale, so the face button (`faceHeight` texels) spans the glyph's 2r and the
    // rest keep their size next to it: a bumper stays lower than a face button, a D-pad a little taller.
    constexpr Size ArtSize(float texWidth, float texHeight, float faceHeight, float r) {
        const float scale = faceHeight > 0 ? 2.0F * r / faceHeight : 0.0F;
        return {texWidth * scale, texHeight * scale};
    }

    // The pack's own L1/R1/L2/R2 lettering is a fifth of the button, unreadable at hint size, and its Options/Share
    // art is a pill under tiny text: those ship blank and FusionUI letters them itself.
    constexpr bool LetteredPlayStationArt(std::uint32_t button) {
        return button >= FUSIONUI_PAD_LB && button <= FUSIONUI_PAD_START;
    }
    // Options and Share are a box that stretches its middle to fit the word.
    constexpr bool StretchesToLabel(std::uint32_t button) { return button == FUSIONUI_PAD_BACK || button == FUSIONUI_PAD_START; }

    inline constexpr float kLabelCap = 0.55F;  // capitals' share of the art's height
    inline constexpr float kLabelFit = 0.8F;   // widest the label may run across fixed-width art

    // Font size for a label whose capitals stand `capPerEm` of an em and that runs `widthPerEm` ems wide: kLabelCap of
    // the art's height, shrunk to kLabelFit of its width unless the art stretches.
    constexpr float LabelFontSize(Size art, float capPerEm, float widthPerEm, bool stretches) {
        if (capPerEm <= 0) return 0;
        const float size = kLabelCap * art.height / capPerEm;
        return stretches || widthPerEm <= 0 ? size : std::min(size, kLabelFit * art.width / widthPerEm);
    }

    // A stretching box keeps half its height of margin around the label and never shrinks below its art.
    constexpr float LabelBoxWidth(Size art, float textWidth) { return std::max(art.width, textWidth + 0.5F * art.height); }
}
