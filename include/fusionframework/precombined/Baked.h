#pragma once

#include "fusionframework/precombined/Geometry.h"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

// Finds one object's triangles in a mesh the engine baked many into. It copies each object's triangles in as one unbroken
// block (a block a level of detail), with vertices no other block uses. Engine-free.
namespace fusionframework::precombined {

// One drawn shape of a model: its triangles at each level of detail, and its bounds in the model's frame.
struct DrawnShape {
    std::array<std::uint32_t, 3> triangles{};
    // How far from corner to corner each level's own triangles reach: the finest can be a few splinters.
    std::array<float, 3> across{};
    Aabb bounds;
    // Where the model holds it: the game notes an instanced copy by this, not by the object's own spot.
    Vec3 at;
    float scale = 1;
};

struct Block {
    std::uint32_t firstTriangle = 0, triangles = 0;
};

// How far a baked corner may be from the model's: half floats of a 4096-unit cell step by 2 units at its far edge.
inline constexpr float kBakedSlack = 2.5F;

inline std::vector<Block> FindBlocks(std::span<const Vec3> vertices, std::span<const std::uint16_t> indices, const Place& place, std::span<const DrawnShape> shapes)
{
    std::vector<Block> found;
    const auto count = static_cast<std::uint32_t>(indices.size() / 3);
    for (const auto& shape : shapes) {
        const Aabb grown = shape.bounds.Grown(kBakedSlack / place.scale);
        const Aabb around = place.Around(grown);
        std::vector<char> held(vertices.size());
        for (std::size_t i = 0; i < vertices.size(); ++i) held[i] = around.Holds(vertices[i]) && grown.Holds(place.ToLocal(vertices[i]));
        const auto inside = [&](std::uint32_t t) {
            return indices[t * 3] < held.size() && indices[t * 3 + 1] < held.size() && indices[t * 3 + 2] < held.size() && held[indices[t * 3]] && held[indices[t * 3 + 1]] &&
                held[indices[t * 3 + 2]];
        };
        for (std::uint32_t run = 0; run < count;) {
            if (!inside(run)) {
                ++run;
                continue;
            }
            std::uint32_t end = run;
            while (end < count && inside(end)) ++end;
            for (std::size_t level = 0; level < shape.triangles.size(); ++level) {
                const auto wanted = shape.triangles[level];
                if (!wanted || wanted > end - run) continue;
                for (std::uint32_t start = run; start + wanted <= end; ++start) {
                    // Its vertices are its own: the triangles either side use none of them.
                    std::uint16_t low = 0xFFFF, high = 0;
                    for (std::uint32_t i = start * 3; i < (start + wanted) * 3; ++i) {
                        low = std::min(low, indices[i]);
                        high = std::max(high, indices[i]);
                    }
                    const auto apart = [&](std::uint32_t t) {
                        for (std::uint32_t i = t * 3; i < t * 3 + 3; ++i)
                            if (indices[i] >= low && indices[i] <= high) return false;
                        return true;
                    };
                    if ((start && !apart(start - 1)) || (start + wanted < count && !apart(start + wanted))) continue;
                    // A neighbour's scrap of the same count is of another size.
                    Aabb filled;
                    for (std::uint32_t i = start * 3; i < (start + wanted) * 3; ++i) filled.Add(place.ToLocal(vertices[indices[i]]));
                    if (std::abs((filled.max - filled.min).Length() - shape.across[level]) > shape.across[level] * 0.1F + 2 * kBakedSlack / place.scale) continue;
                    const bool known = std::ranges::any_of(found, [&](const Block& b) { return b.firstTriangle == start && b.triangles == wanted; });
                    if (!known) found.push_back({start, wanted});
                    start += wanted - 1;
                }
            }
            run = end;
        }
    }
    return found;
}

// The same from the object's bounds alone, without its shapes: each unbroken run of triangles wholly inside `bounds`
// (in `place`'s frame) whose vertices are its own and that reaches across at least half of them. A scrap of rubble baked
// against the object is left.
inline std::vector<Block> FindBoxBlocks(std::span<const Vec3> vertices, std::span<const std::uint16_t> indices, const Place& place, const Aabb& bounds)
{
    std::vector<Block> found;
    const auto count = static_cast<std::uint32_t>(indices.size() / 3);
    const Aabb grown = bounds.Grown(kBakedSlack / place.scale), around = place.Around(grown);
    std::vector<char> held(vertices.size());
    for (std::size_t i = 0; i < vertices.size(); ++i) held[i] = around.Holds(vertices[i]) && grown.Holds(place.ToLocal(vertices[i]));
    const auto inside = [&](std::uint32_t t) {
        for (std::uint32_t i = t * 3; i < t * 3 + 3; ++i)
            if (indices[i] >= held.size() || !held[indices[i]]) return false;
        return true;
    };
    const float least = (bounds.max - bounds.min).Length() / 2;
    for (std::uint32_t run = 0; run < count;) {
        if (!inside(run)) {
            ++run;
            continue;
        }
        std::uint32_t end = run;
        while (end < count && inside(end)) ++end;
        std::uint16_t low = 0xFFFF, high = 0;
        Aabb filled;
        for (std::uint32_t i = run * 3; i < end * 3; ++i) {
            low = std::min(low, indices[i]);
            high = std::max(high, indices[i]);
            filled.Add(place.ToLocal(vertices[indices[i]]));
        }
        const auto apart = [&](std::uint32_t t) {
            for (std::uint32_t i = t * 3; i < t * 3 + 3; ++i)
                if (indices[i] >= low && indices[i] <= high) return false;
            return true;
        };
        if ((!run || apart(run - 1)) && (end == count || apart(end)) && (filled.max - filled.min).Length() >= least) found.push_back({run, end - run});
        run = end;
    }
    return found;
}
}
