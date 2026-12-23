#pragma once
#include "fusionui/screens/IconRun.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <vector>

namespace fusionui::core::iconruns {
    struct Fit {
        int x0 = 0, y0 = 0;  // the drawn pixels' top-left on the run grid
        float unit = 0, left = 0, top = 0;
    };

    inline std::optional<Fit> FitRuns(std::span<const screens::hud::IconRun> runs, float cx, float cy, float box) {
        int x0 = std::numeric_limits<int>::max(), y0 = x0, x1 = std::numeric_limits<int>::min(), y1 = x1;
        for (const auto& r : runs) {
            x0 = std::min(x0, r.x);
            x1 = std::max(x1, r.x + r.length);
            y0 = std::min(y0, r.y);
            y1 = std::max(y1, r.y + 1);
        }
        if (x1 <= x0 || y1 <= y0) return std::nullopt;
        const float unit = box / static_cast<float>(std::max(x1 - x0, y1 - y0));
        return Fit{x0, y0, unit, cx - unit * static_cast<float>(x1 - x0) / 2, cy - unit * static_cast<float>(y1 - y0) / 2};
    }

    // The runs resampled onto whole screen pixels: each pixel's alpha is the run area covering it (a box filter), so a
    // 64-cell icon shrunk to 30 pixels or grown to 60 stays smooth instead of snapping cells to pixel centres.
    struct Coverage {
        int x0 = 0, y0 = 0, width = 0, height = 0;
        std::vector<float> alpha;  // 0..1, row-major
    };

    // `left`/`top` place the run grid's cell (gx0, gy0) on screen; `unitX`/`unitY` are a cell's size in pixels.
    inline Coverage Rasterize(std::span<const screens::hud::IconRun> runs, int gx0, int gy0, float left, float top, float unitX, float unitY) {
        Coverage out;
        if (runs.empty() || unitX <= 0 || unitY <= 0) return out;
        float x1 = -std::numeric_limits<float>::max(), y1 = x1, xa = std::numeric_limits<float>::max(), ya = xa;
        for (const auto& r : runs) {
            if (r.length <= 0) continue;
            xa = std::min(xa, left + unitX * static_cast<float>(r.x - gx0));
            ya = std::min(ya, top + unitY * static_cast<float>(r.y - gy0));
            x1 = std::max(x1, left + unitX * static_cast<float>(r.x + r.length - gx0));
            y1 = std::max(y1, top + unitY * static_cast<float>(r.y + 1 - gy0));
        }
        if (x1 <= xa || y1 <= ya) return out;
        out.x0 = static_cast<int>(std::floor(xa));
        out.y0 = static_cast<int>(std::floor(ya));
        out.width = static_cast<int>(std::ceil(x1)) - out.x0;
        out.height = static_cast<int>(std::ceil(y1)) - out.y0;
        out.alpha.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height), 0.0F);
        for (const auto& r : runs) {
            if (r.length <= 0) continue;
            const float weight = static_cast<float>(std::clamp(r.alpha, 0, 255)) / 255.0F;
            const float ax = left + unitX * static_cast<float>(r.x - gx0) - static_cast<float>(out.x0);
            const float bx = ax + unitX * static_cast<float>(r.length);
            const float ay = top + unitY * static_cast<float>(r.y - gy0) - static_cast<float>(out.y0), by = ay + unitY;
            for (int py = std::max(0, static_cast<int>(ay)); py < out.height && static_cast<float>(py) < by; ++py) {
                const float h = std::min(by, static_cast<float>(py + 1)) - std::max(ay, static_cast<float>(py));
                if (h <= 0) continue;
                auto* row = out.alpha.data() + static_cast<std::size_t>(py) * static_cast<std::size_t>(out.width);
                for (int px = std::max(0, static_cast<int>(ax)); px < out.width && static_cast<float>(px) < bx; ++px) {
                    const float w = std::min(bx, static_cast<float>(px + 1)) - std::max(ax, static_cast<float>(px));
                    if (w > 0) row[px] += weight * w * h;
                }
            }
        }
        for (auto& a : out.alpha) a = std::min(a, 1.0F);
        return out;
    }

    inline void DrawCoverage(ImDrawList* list, const Coverage& cover, ImU32 tint) {
        const float alpha = static_cast<float>((tint >> IM_COL32_A_SHIFT) & 0xFF);
        for (int y = 0; y < cover.height; ++y) {
            const auto* row = cover.alpha.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(cover.width);
            for (int x = 0; x < cover.width;) {
                const auto a = static_cast<ImU32>(alpha * row[x] + 0.5F);
                int end = x + 1;
                while (end < cover.width && static_cast<ImU32>(alpha * row[end] + 0.5F) == a) ++end;
                if (a) {
                    const float px = static_cast<float>(cover.x0 + x), py = static_cast<float>(cover.y0 + y);
                    list->AddRectFilled({px, py}, {static_cast<float>(cover.x0 + end), py + 1}, (tint & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT));
                }
                x = end;
            }
        }
    }

    // Runs keep their drawing order, so a later colour lies over an earlier one.
    template <class Draw>
    void ForEachColor(std::span<const screens::hud::IconRun> runs, ImU32 tint, Draw draw) {
        for (std::size_t start = 0; start < runs.size();) {
            std::size_t end = start + 1;
            while (end < runs.size() && runs[end].color == runs[start].color) ++end;
            const auto c = runs[start].color;
            draw(runs.subspan(start, end - start), c ? IM_COL32(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF, tint >> IM_COL32_A_SHIFT & 0xFF) : tint);
            start = end;
        }
    }

    template <class ToScreen>
    void DrawRuns(ImDrawList* list, std::span<const screens::hud::IconRun> runs, float cx, float cy, float box, ImU32 tint, ToScreen to) {
        const auto fit = FitRuns(runs, cx, cy, box);
        if (!fit || fit->unit <= 0) return;
        // Measured across the icon itself: fo4::Stage snaps points within a pixel of the screen's edge onto it, so below
        // 1080 lines one unit at the origin measured nothing and the icon was not drawn.
        const float width = 2 * (cx - fit->left), height = 2 * (cy - fit->top);
        const ImVec2 a = to(fit->left, fit->top), b = to(fit->left + width, fit->top + height);
        const float sx = (b.x - a.x) / width, sy = (b.y - a.y) / height;
        ForEachColor(runs, tint, [&](std::span<const screens::hud::IconRun> part, ImU32 ink) {
            DrawCoverage(list, Rasterize(part, fit->x0, fit->y0, a.x, a.y, sx * fit->unit, sy * fit->unit), ink);
        });
    }

    template <class ToScreen>
    void DrawGrid(ImDrawList* list, std::span<const screens::hud::IconRun> runs, int grid, float cx, float cy, float size, ImU32 tint, ToScreen to) {
        if (grid <= 0) return;
        const ImVec2 a = to(cx - size / 2, cy - size / 2), b = to(cx + size / 2, cy + size / 2);
        ForEachColor(runs, tint, [&](std::span<const screens::hud::IconRun> part, ImU32 ink) {
            DrawCoverage(list, Rasterize(part, 0, 0, a.x, a.y, (b.x - a.x) / static_cast<float>(grid), (b.y - a.y) / static_cast<float>(grid)), ink);
        });
    }
}
