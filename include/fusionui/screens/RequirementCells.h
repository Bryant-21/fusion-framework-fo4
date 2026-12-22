#pragma once
#include "fusionui/screens/IconRun.h"

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::requirements {
    using Run = screens::hud::IconRun;

    // Keep StatRow's ABI. The plain value remains readable by styles without cell support.
    inline constexpr std::string_view prefix = "req:v1:";
    inline constexpr unsigned maxLength = 4096;

    // One or two cells. Icon coordinates are on a 64-pixel grid, tinted by the active palette.
    inline bool Append(std::string& data, std::string_view text, bool unmet, std::span<const Run> runs) {
        if (text.empty() || text.size() > maxLength || runs.size() > maxLength) return false;
        for (const auto& r : runs)
            if (r.x < 0 || r.x >= 64 || r.y < 0 || r.y >= 64 || r.length < 1 || r.length > 64 - r.x ||
                r.alpha < 0 || r.alpha > 255) return false;
        auto word = [&](unsigned n) {
            data.push_back(static_cast<char>(n & 255));
            data.push_back(static_cast<char>(n >> 8));
        };
        word(static_cast<unsigned>(text.size()));
        word(static_cast<unsigned>(runs.size()));
        data.push_back(unmet ? 1 : 0);
        data.append(text);
        for (const auto& r : runs) {
            data.push_back(static_cast<char>(r.x));
            data.push_back(static_cast<char>(r.y));
            data.push_back(static_cast<char>(r.length));
            data.push_back(static_cast<char>(r.alpha));
        }
        return true;
    }

    struct Cell {
        std::string_view text;
        std::vector<Run> runs;
        bool unmet{};
    };

    inline unsigned Decode(std::string_view data, std::array<Cell, 2>& cells) {
        if (!data.starts_with(prefix)) return 0;
        data.remove_prefix(prefix.size());
        unsigned count = 0;
        while (!data.empty()) {
            if (count == cells.size() || data.size() < 5) return 0;
            auto byte = [&](unsigned i) -> int { return static_cast<unsigned char>(data[i]); };
            const unsigned length = byte(0) + 256 * byte(1);
            const unsigned runs = byte(2) + 256 * byte(3);
            if (!length || length > maxLength || runs > maxLength || byte(4) > 1 || data.size() < 5 + length + 4 * runs) return 0;
            auto& cell = cells[count++];
            cell.unmet = byte(4) != 0;
            cell.text = data.substr(5, length);
            data.remove_prefix(5 + length);
            cell.runs.clear();
            cell.runs.reserve(runs);
            for (unsigned i = 0; i < runs; ++i) {
                if (byte(1) >= 64 || !byte(2) || byte(0) + byte(2) > 64) return 0;
                cell.runs.push_back({byte(0), byte(1), byte(2), byte(3)});
                data.remove_prefix(4);
            }
        }
        return count;
    }

    template<class Measure, class Label, class Icon>
    bool Draw(std::string_view data, float left, float right, float size, Measure measure, Label label, Icon icon) {
        if (!data.starts_with(prefix) || right <= left || size <= 0) return false;
        std::array<Cell, 2> cells;
        auto count = Decode(data, cells);
        if (!count) return false;
        const float gap = size * 0.52F;
        float widths[2]{};
        float total = count == 2 ? gap : 0.0F;
        for (unsigned i = 0; i < count; ++i) {
            widths[i] = measure(cells[i].text) + (cells[i].runs.empty() ? 0.0F : size * 1.2F);
            total += widths[i];
        }
        const float scale = std::min(1.0F, (right - left) / std::max(1.0F, total));
        while (count) {
            const auto& cell = cells[--count];
            label(right, size * scale, cell.text, cell.unmet);
            if (!cell.runs.empty()) icon(right - (widths[count] - size * 0.5F) * scale, size * scale, cell.runs, cell.unmet);
            right -= (widths[count] + gap) * scale;
        }
        return true;
    }
}
