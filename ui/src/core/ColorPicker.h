#pragma once
// The color picker's model. A color is 0x00BBGGRR, IM_COL32's order without its alpha.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace fusionui::core::colorpicker {
    struct Hsv {
        float h = 0, s = 0, v = 0;  // 0-360, 0-1, 0-1
    };

    inline float WrapHue(float hue) {
        hue = std::fmod(hue, 360.0F);
        return hue < 0 ? hue + 360 : hue;
    }

    inline std::uint32_t FromHsv(const Hsv& hsv) {
        const auto channel = [&](float offset) {
            const float k = std::fmod(offset + WrapHue(hsv.h) / 60, 6.0F);
            const float value = hsv.v * (1 - hsv.s * std::clamp(std::min(k, 4 - k), 0.0F, 1.0F));
            return static_cast<std::uint32_t>(std::lround(std::clamp(value, 0.0F, 1.0F) * 255));
        };
        return channel(5) | channel(3) << 8 | channel(1) << 16;
    }

    // `keep` gives a grey its hue, and black its saturation too: the color alone has neither.
    inline Hsv ToHsv(std::uint32_t color, const Hsv& keep = {}) {
        const float r = static_cast<float>(color & 0xFF) / 255, g = static_cast<float>(color >> 8 & 0xFF) / 255, b = static_cast<float>(color >> 16 & 0xFF) / 255;
        const float high = std::max({r, g, b}), span = high - std::min({r, g, b});
        Hsv out{keep.h, keep.s, high};
        if (high <= 0) return out;
        out.s = span / high;
        if (span <= 0) return out;
        out.h = WrapHue(60 * (high == r ? (g - b) / span : high == g ? 2 + (b - r) / span : 4 + (r - g) / span));
        return out;
    }

    // "RRGGBB"
    inline std::string HexText(std::uint32_t color) {
        static constexpr char kDigits[] = "0123456789ABCDEF";
        std::string out;
        for (const int shift : {0, 8, 16}) out += {kDigits[color >> (shift + 4) & 0xF], kDigits[color >> shift & 0xF]};
        return out;
    }

    // "RRGGBB" or "#RRGGBB", either case.
    inline std::optional<std::uint32_t> ParseHex(std::string_view text) {
        if (text.starts_with('#')) text.remove_prefix(1);
        if (text.size() != 6) return std::nullopt;
        std::uint32_t color = 0;
        for (std::size_t i = 0; i < 6; ++i) {
            const char c = text[i];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) return std::nullopt;
            color |= static_cast<std::uint32_t>(digit) << (i / 2 * 8 + (i % 2 ? 0 : 4));
        }
        return color;
    }

    struct Preset {
        const char* name;
        std::uint32_t color;
    };
    // Swatches every settings picker offers.
    inline constexpr std::array kPresets{
        Preset{"Fallout 4 green", 0x15FF12}, Preset{"New Vegas amber", 0x42B6FF}, Preset{"Fallout 76 cream", 0xCBFFFF},
        Preset{"Fallout 76 gold", 0x5BCBF5}, Preset{"Skyrim blue", 0xCC6630},     Preset{"Starfield white", 0xFFFFFF},
        Preset{"Starfield red", 0x241CE6},   Preset{"Fallout 4 blue", 0xFFCF2E},  Preset{"Vault 21 gold", 0x29D6FF},
    };

    // In the order up / down moves through them.
    enum class Part : std::uint8_t { Current, Hex, Hue, Saturation, Brightness, Red, Green, Blue, Swatches };
    inline constexpr std::array kRows{Part::Hue, Part::Saturation, Part::Brightness, Part::Red, Part::Green, Part::Blue};
    constexpr bool IsRow(Part part) { return part >= Part::Hue && part <= Part::Blue; }

    struct Range {
        float max, step;
    };
    constexpr Range RangeOf(Part part) {
        if (part == Part::Hue) return {360, 5};
        return part <= Part::Brightness ? Range{100, 2} : Range{255, 5};
    }

    enum class Drag : std::uint8_t { None, Ring, Square, Row };

    // One color being picked; the caller keeps it. Hold one per color to pick several.
    struct State {
        Hsv hsv;                    // the truth, so a trip to grey or black keeps the hue
        std::uint32_t current = 0;  // the color it opened with
        Part part = Part::Hue;
        Drag drag = Drag::None;
        int swatch = 0;
        int swatchRow = 0;  // the first one shown
        int editFrames = 0;
        std::string text;

        static State Open(std::uint32_t color) {
            State out;
            out.Set(color);
            out.current = color & 0xFFFFFF;
            return out;
        }

        std::uint32_t Color() const { return FromHsv(hsv); }
        void Set(std::uint32_t color) { hsv = ToHsv(color & 0xFFFFFF, hsv); }
        // Typing a number or a hex color: the keys belong to the text field.
        bool Editing() const { return editFrames != 0; }

        float Value(Part row) const {
            switch (row) {
            case Part::Hue: return hsv.h;
            case Part::Saturation: return hsv.s * 100;
            case Part::Brightness: return hsv.v * 100;
            default: return static_cast<float>(Color() >> Shift(row) & 0xFF);
            }
        }

        void SetValue(Part row, float value) {
            if (!std::isfinite(value)) return;
            value = std::clamp(value, 0.0F, RangeOf(row).max);
            switch (row) {
            case Part::Hue: hsv.h = value; break;
            case Part::Saturation: hsv.s = value / 100; break;
            case Part::Brightness: hsv.v = value / 100; break;
            default: Set((Color() & ~(0xFFu << Shift(row))) | static_cast<std::uint32_t>(std::lround(value)) << Shift(row)); break;
            }
        }

        void Step(Part row, int steps) {
            const auto range = RangeOf(row);
            const float value = std::round(Value(row)) + static_cast<float>(steps) * range.step;
            SetValue(row, row == Part::Hue ? WrapHue(value) : value);
        }

        void Move(int dy, int swatches, int columns) {
            if (part == Part::Swatches) {
                const int next = swatch + dy * columns, lastRow = (swatches - 1) / columns;
                if (next >= 0 && (next < swatches || swatch / columns < lastRow)) {
                    swatch = std::min(next, swatches - 1);
                    return;
                }
            }
            const auto last = swatches > 0 ? Part::Swatches : Part::Blue;
            const auto to = static_cast<Part>(std::clamp(static_cast<int>(part) + dy, 0, static_cast<int>(last)));
            if (to == Part::Swatches && part != Part::Swatches) swatch = 0;
            part = to;
        }

    private:
        static constexpr int Shift(Part row) { return (static_cast<int>(row) - static_cast<int>(Part::Red)) * 8; }
    };

    struct Box {
        float x, y, w, h;
    };

    struct Layout {
        Box wheel, preview, hex, rows, swatches;
        float rowPitch = 0, cell = 0;
        int columns = 1, swatchRows = 0;
    };

    inline constexpr float kWide = 560;

    // Wide: wheel, values and swatches side by side. Narrower: the values and the swatches under the wheel (326 x 330 and up).
    inline Layout LayoutFor(const Box& box, int swatches) {
        Layout out;
        const bool wide = box.w >= kWide;
        const float side = wide ? std::min(box.h - 90, box.w * 0.3F) : std::min(150.0F, box.w * 0.46F);
        out.wheel = {box.x, box.y, side, side};
        if (wide) {
            const float x = box.x + side + 24, rest = box.x + box.w - x, rowsW = swatches > 0 ? rest * 0.6F : rest;
            out.preview = {box.x, box.y + side + 10, side, 30};
            out.hex = {box.x, box.y + side + 64, side, 26};
            out.rowPitch = std::min(34.0F, box.h / static_cast<float>(kRows.size()));
            out.rows = {x, box.y, rowsW, out.rowPitch * static_cast<float>(kRows.size())};
            out.swatches = {x + rowsW + 24, box.y, rest - rowsW - 24, box.h};
        } else {
            const float x = box.x + side + 14, w = box.x + box.w - x;
            out.preview = {x, box.y + 12, w, 56};
            out.hex = {x, box.y + 106, w, 26};
            out.rowPitch = 23;
            out.rows = {box.x, box.y + side + 10, box.w, out.rowPitch * static_cast<float>(kRows.size())};
            const float y = out.rows.y + out.rows.h + 10;
            out.swatches = {box.x, y, box.w, box.y + box.h - y};
        }
        if (swatches > 0) {
            out.columns = std::max(1, static_cast<int>(out.swatches.w / 25));
            out.cell = out.swatches.w / static_cast<float>(out.columns);
            out.swatchRows = std::max(0, static_cast<int>(out.swatches.h / out.cell));
        }
        return out;
    }
}
