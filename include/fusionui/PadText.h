#pragma once
// Pad buttons inside running text (a message body, a help line). Token(pad, keyboard) names a button in the text; the
// pad-text drawers (hudDraw::PadText / PadWrapped) draw its shared glyph while a pad is in use and `keyboard` otherwise.
#include "fusionui/Abi.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::padtext {
    inline constexpr char kMark = '\x1F';  // ASCII unit separator: no game text carries it
    inline constexpr std::uint32_t kNoPad = 0xFFFFFFFFu;

    // kMark, the FUSIONUI_PAD_* as one byte ('a' + pad), the keyboard text, kMark. A pad with no glyph is just `keyboard`.
    inline std::string Token(std::uint32_t pad, std::string_view keyboard) {
        if (pad >= FUSIONUI_PAD_COUNT) return std::string(keyboard);
        std::string token{kMark, static_cast<char>('a' + pad)};
        token += keyboard;
        token += kMark;
        return token;
    }

    struct Run {
        std::string_view text;     // the keyboard text of a button
        std::uint32_t pad = kNoPad;  // FUSIONUI_PAD_*, or kNoPad for plain text
        bool operator==(const Run&) const = default;
    };

    // The text as plain runs and buttons, in order. A malformed token (no closing mark, a bad button byte) reads as plain
    // text without its mark.
    inline std::vector<Run> Split(std::string_view text) {
        std::vector<Run> runs;
        std::size_t plain = 0;
        const auto flush = [&](std::size_t end) {
            if (end > plain) runs.push_back({text.substr(plain, end - plain)});
        };
        for (std::size_t i = text.find(kMark); i != std::string_view::npos; i = text.find(kMark, plain)) {
            flush(i);
            const auto close = text.find(kMark, i + 1);
            const auto pad = i + 1 < text.size() ? static_cast<std::uint32_t>(text[i + 1] - 'a') : kNoPad;
            if (close == std::string_view::npos || pad >= FUSIONUI_PAD_COUNT) {
                plain = i + 1;
                continue;
            }
            runs.push_back({text.substr(i + 2, close - i - 2), pad});
            plain = close + 1;
        }
        flush(text.size());
        return runs;
    }

    // The text with each button as its keyboard text.
    inline std::string Plain(std::string_view text) {
        if (text.find(kMark) == std::string_view::npos) return std::string(text);
        std::string out;
        for (const auto& run : Split(text)) out += run.text;
        return out;
    }
}
