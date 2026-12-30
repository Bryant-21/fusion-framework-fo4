#pragma once
#include <string_view>

namespace fusionui::core::glyphrun {
    // Calls draw(first, last, before, index) for each UTF-8 glyph of `text`, `before` being the width of the text ahead of
    // it. The width is carried along: measuring that text again per glyph took seconds a frame for a page-long line.
    template <class Measure, class Draw>
    void Place(std::string_view text, Measure&& measure, Draw&& draw) {
        const char* const end = text.data() + text.size();
        float before = 0;
        int index = 0;
        for (const char* p = text.data(); p < end; ++index) {
            const char* next = p + 1;
            while (next < end && (static_cast<unsigned char>(*next) & 0xC0) == 0x80) ++next;
            draw(p, next, before, index);
            before += measure(p, next);
            p = next;
        }
    }
}
