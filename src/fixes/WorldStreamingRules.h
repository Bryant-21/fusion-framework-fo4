#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace fusionfixes::streaming {
struct Cell {
    int x, y;
    bool operator==(const Cell&) const = default;
};

constexpr std::uint64_t VisibilityKey(std::uint32_t world, Cell cell)
{
    if (!world || cell.x < -32768 || cell.x > 32767 || cell.y < -32768 || cell.y > 32767) return 0;
    return (std::uint64_t{ world } << 32) | (static_cast<unsigned>(cell.x) << 16) | static_cast<std::uint16_t>(cell.y);
}

struct Point {
    float x{}, y{};
};

struct Motion {
    Point position{}, velocity{}, previous{};  // cells, cells per second
    float elapsed{};
    bool started{};
    std::array<std::optional<Cell>, 12> recent{};
    unsigned cursor{};

    bool Sample(Point at, float delta)
    {
        if (!started || delta <= 0 || delta > 0.25F) {
            *this = { .position = at, .started = true };
            return false;
        }
        elapsed += delta;
        if (elapsed < 0.1F) return false;
        const Point step{ (at.x - position.x) / elapsed, (at.y - position.y) / elapsed };
        elapsed = 0;
        position = at;
        const float speed = std::hypot(step.x, step.y);
        const bool moving = speed >= 0.1F && speed <= 4.0F;
        // Sitting down can shift the player several metres in a single sample.
        const bool travelling = moving && step.x * previous.x + step.y * previous.y > 0;
        previous = moving ? step : Point{};
        velocity = travelling ? step : Point{};
        return travelling;
    }

    // Zero is reserved for critical 3D. One is already the game's best ordinary priority.
    unsigned Priority(int dx, int dy, unsigned normal) const
    {
        const float ahead = dx * velocity.x + dy * velocity.y;
        const float across = dx * velocity.y - dy * velocity.x;
        return normal >= 2 && normal <= 4 && ahead > 0 && std::abs(across) <= ahead ? normal - 1 : normal;
    }

    std::optional<Cell> Next(Cell centre, Cell queued, int radius, bool busy)
    {
        const bool vertical = std::abs(velocity.y) > std::abs(velocity.x);
        const float along = vertical ? velocity.y : velocity.x;
        if (along == 0) return {};
        const float from = vertical ? position.y : position.x;
        const int origin = vertical ? centre.y : centre.x;
        const int sign = along > 0 ? 1 : -1;
        const int crossing = sign * (static_cast<int>(std::floor(from + 2.0F * along)) - origin);
        for (int row = 1; row <= std::min(crossing, busy ? 1 : 2); ++row) {
            const int edge = origin + sign * (radius + row);
            const float time = (edge + 0.5F - from) / along;
            const int middle = static_cast<int>(std::floor(vertical ? position.x + time * velocity.x : position.y + time * velocity.y));
            for (int offset : { 0, -1, 1 }) {
                if (busy && offset) break;
                const Cell cell = vertical ? Cell{ middle + offset, edge } : Cell{ edge, middle + offset };
                if (cell.x < -32768 || cell.x > 32767 || cell.y < -32768 || cell.y > 32767) continue;
                if (std::abs(cell.x - centre.x) > radius + row || std::abs(cell.y - centre.y) > radius + row) continue;
                if (std::abs(cell.x - queued.x) <= radius && std::abs(cell.y - queued.y) <= radius) continue;
                if (std::ranges::find(recent, std::optional{ cell }) != recent.end()) continue;
                recent[cursor++ % recent.size()] = cell;
                return cell;
            }
        }
        return {};
    }

    std::optional<Cell> GeometryTarget(Cell centre, Cell queued, int radius, std::optional<Cell> active = {}) const
    {
        // File reads may cover a strip. Geometry follows only its centre, independent of the file history.
        Motion ray{ .position = position, .velocity = velocity };
        const auto cell = ray.Next(centre, centre, radius, true);
        // Never start inside a queued strip. Keep an existing prediction through the loader's handoff.
        if (cell && cell != active && std::abs(cell->x - queued.x) <= radius && std::abs(cell->y - queued.y) <= radius) return {};
        // CDX packs each axis into 12 bits. A larger coordinate would request a different cell.
        if (cell && (cell->x < -2048 || cell->x > 2047 || cell->y < -2048 || cell->y > 2047)) return {};
        return cell;
    }
};
}
