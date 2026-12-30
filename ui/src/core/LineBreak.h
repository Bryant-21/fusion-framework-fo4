#pragma once
#include "fusionui/PadText.h"

#include <algorithm>
#include <string_view>
#include <vector>

// Word wrap for every language the UI shows: breaks at spaces, and also between Chinese, Japanese and Korean characters,
// which have no spaces. Never before closing punctuation or small kana, never after an opening bracket.
namespace fusionui::core::linebreak {
    inline bool Continuation(char c) { return (static_cast<unsigned char>(c) & 0xC0) == 0x80; }

    // A pad button's token (fusionui/PadText.h) is one character.
    inline const char* Next(const char* p, const char* end) {
        if (*p == padtext::kMark)
            if (const char* close = std::find(p + 1, end, padtext::kMark); close < end) return close + 1;
        for (++p; p < end && Continuation(*p); ++p) {}
        return p;
    }

    inline char32_t Decode(const char* p, const char* end) {
        const auto byte = static_cast<unsigned char>(*p);
        const int extra = byte >= 0xF0 ? 3 : byte >= 0xE0 ? 2 : byte >= 0xC0 ? 1 : 0;
        char32_t code = extra ? byte & (0x3F >> extra) : byte;
        for (int i = 1; i <= extra && p + i < end; ++i) code = code << 6 | (static_cast<unsigned char>(p[i]) & 0x3F);
        return code;
    }

    inline bool Wide(char32_t c) {
        return (c >= 0x1100 && c <= 0x11FF) || (c >= 0x2E80 && c <= 0xA4CF) || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xAC00 && c <= 0xD7FF) ||
               (c >= 0xF900 && c <= 0xFAFF) || (c >= 0xFE30 && c <= 0xFE4F) || (c >= 0xFF00 && c <= 0xFFEF) || c >= 0x20000;
    }

    inline bool NoBreakBefore(char32_t c) {
        static constexpr std::u32string_view kClosing =
            U"、。，．：；！？）］｝」』】〕〉》〗〙〛・ー…‥ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶ々〻ゝゞヽヾ!%),.:;?]}｣､｡ｰ";
        return kClosing.find(c) != std::u32string_view::npos;
    }

    inline bool NoBreakAfter(char32_t c) {
        static constexpr std::u32string_view kOpening = U"（［｛「『【〔〈《〖〘〚([{｢";
        return kOpening.find(c) != std::u32string_view::npos;
    }

    // Where the line starting at `begin` ends so it fits `width`: at the last break opportunity, else at the character
    // that overflows. `measure(a, b)` measures the bytes [a, b). The returned end is never `begin` unless begin == end.
    template <class Width>
    const char* LineEnd(const char* begin, const char* end, float width, Width&& measure) {
        float drawn = 0;
        const char* lastBreak = nullptr;
        char32_t previous = 0;
        for (const char* p = begin; p < end;) {
            const char* next = Next(p, end);
            const char32_t code = Decode(p, end);
            if (p != begin && (code == ' ' || code == '\t' || ((Wide(code) || Wide(previous)) && !NoBreakBefore(code) && !NoBreakAfter(previous))))
                lastBreak = p;
            drawn += measure(p, next);
            if (drawn > width && p != begin) return lastBreak ? lastBreak : p;
            previous = code;
            p = next;
        }
        return end;
    }

    // `text` split at its newlines and wrapped to `width`; spaces at a wrap are dropped.
    template <class Width>
    std::vector<std::string_view> Lines(std::string_view text, float width, Width&& measure) {
        std::vector<std::string_view> lines;
        const char* begin = text.data();
        const char* end = begin + text.size();
        while (begin < end) {
            const char* newline = std::find(begin, end, '\n');
            const char* stop = newline > begin && newline[-1] == '\r' ? newline - 1 : newline;
            const char* next = LineEnd(begin, stop, width, measure);
            std::string_view line{begin, static_cast<std::size_t>(next - begin)};
            while (!line.empty() && (line.back() == ' ' || line.back() == '\t')) line.remove_suffix(1);
            lines.push_back(line);
            begin = next;
            while (begin < stop && (*begin == ' ' || *begin == '\t')) ++begin;
            if (begin == stop) begin = newline < end ? newline + 1 : end;
        }
        return lines;
    }
}
