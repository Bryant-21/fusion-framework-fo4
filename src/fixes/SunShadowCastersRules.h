#pragma once

#include "fusionframework/precombined/PreVis.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <span>
#include <vector>

namespace fusionfixes::suncasters {
    using fusionframework::precombined::Aabb;
    using fusionframework::precombined::Dot;
    using fusionframework::precombined::Vec3;
    using fusionframework::precombined::previs::Cone;

    // Distant land, water, cloud cards and lit lamps come as cubes this large or larger; people and most cars stay below.
    // What such a cube holds needs no box of its own over loaded ground: the sunlight that reaches it ends on that ground.
    constexpr float kLargeHalfSize = 512.0F;
    // Room for the camera's and the sun's movement between the visibility query and the frame.
    constexpr float kSlack = 64.0F;
    // shortcut: more openings than this in view let every caster through, raise it once their cost is measured.
    constexpr std::size_t kMaxViews = 32;

    // The boxes are cubes, so one side is enough.
    inline bool Large(const Aabb& box) { return !((box.max.x - box.min.x) * 0.5F < kLargeHalfSize); }

    inline std::vector<Aabb> WithoutLarge(std::span<const Aabb> boxes)
    {
        std::vector<Aabb> kept;
        kept.reserve(boxes.size());
        std::ranges::copy_if(boxes, std::back_inserter(kept), [](const Aabb& box) { return !Large(box); });
        return kept;
    }

    struct View {
        Vec3 eye, forward, up, right;
        // Slopes of the view's sides: left and bottom are negative.
        float left, rightward, top, bottom;
        float reach;

        bool Meets(const Aabb& box) const
        {
            const auto centre = box.Centre() - eye;
            const auto half = box.Half();
            const auto inside = [&](Vec3 inward, float from) {
                return Dot(centre, inward) + std::abs(inward.x) * half.x + std::abs(inward.y) * half.y + std::abs(inward.z) * half.z >= from;
            };
            return inside(forward, 0) && inside(forward * -1, -reach) && inside(right - forward * left, 0) &&
                   inside(forward * rightward - right, 0) && inside(up - forward * bottom, 0) && inside(forward * top - up, 0);
        }
    };

    constexpr float kCellSize = 4096.0F;
    constexpr float kTileSize = 1024.0F;
    constexpr int kTilesPerSide = 4;
    // Heights come in four quarters of 17 x 17 points, 128 units apart, south-west first.
    constexpr int kQuarterPoints = 17;
    constexpr int kTileSteps = 8;
    // How far distant land may lie under or over the loaded ground.
    constexpr float kDistantRoom = 512.0F;

    struct Ground {
        int x, y;
        const float* heights;
        float base;
        bool drawn;
    };

    // The depth picture of the visibility files can end at a wall the game does not draw, and it is open sky past the loaded
    // cells. Ground is drawn as whole cells, so it can be in view there, and then its shadows need their casters.
    // `seen` answers for distant land: the game draws that only where the depth picture is open.
    inline void AddGround(std::span<const Ground> cells, const View& view, auto&& seen, std::vector<Aabb>& boxes)
    {
        Aabb all;
        for (const auto& cell : cells) {
            for (int tile = 0; tile < kTilesPerSide * kTilesPerSide; ++tile) {
                const int column = tile % kTilesPerSide, row = tile / kTilesPerSide;
                const auto* quarter = cell.heights + (row / 2 * 2 + column / 2) * kQuarterPoints * kQuarterPoints;
                const Vec3 corner{ static_cast<float>(cell.x) * kCellSize + static_cast<float>(column) * kTileSize,
                    static_cast<float>(cell.y) * kCellSize + static_cast<float>(row) * kTileSize, cell.base };
                Aabb box;
                for (int y = row % 2 * kTileSteps, lastY = y + kTileSteps; y <= lastY; ++y)
                    for (int x = column % 2 * kTileSteps, lastX = x + kTileSteps; x <= lastX; ++x) {
                        const float height = quarter[y * kQuarterPoints + x];
                        box.min.z = std::min(box.min.z, height);
                        box.max.z = std::max(box.max.z, height);
                    }
                box = { { corner.x, corner.y, corner.z + box.min.z }, { corner.x + kTileSize, corner.y + kTileSize, corner.z + box.max.z } };
                all.Add(box.min);
                all.Add(box.max);
                if (cell.drawn && view.Meets(box)) boxes.push_back(box);
            }
        }
        const auto tileOf = [](float at) { return static_cast<int>(std::floor(at / kTileSize)); };
        for (int y = tileOf(view.eye.y - view.reach); y <= tileOf(view.eye.y + view.reach); ++y)
            for (int x = tileOf(view.eye.x - view.reach); x <= tileOf(view.eye.x + view.reach); ++x) {
                const int cellX = x >> 2, cellY = y >> 2;
                if (std::ranges::any_of(cells, [&](const Ground& cell) { return cell.x == cellX && cell.y == cellY; })) continue;
                const Aabb box{ { static_cast<float>(x) * kTileSize, static_cast<float>(y) * kTileSize, all.min.z - kDistantRoom },
                    { static_cast<float>(x + 1) * kTileSize, static_cast<float>(y + 1) * kTileSize, all.max.z + kDistantRoom } };
                if (view.Meets(box) && seen(box)) boxes.push_back(box);
            }
    }

    // Adds boxes that hold everything seen through one opening, up to `reach` in front of the camera. A chain of boxes
    // that grow with the distance: one box for all of it would let every caster beside the view through as well.
    inline void AddView(const Cone& cone, Vec3 eye, Vec3 forward, float reach, std::vector<Aabb>& boxes)
    {
        const float spread = cone.slope / cone.cosine;
        const auto across = [](float axis) { return std::sqrt(std::max(0.0F, 1 - axis * axis)); };
        // `reach` counts along the view and depth along the opening's axis; no ray of the view is 60 degrees off its middle.
        const float facing = Dot(cone.axis, forward);
        const float end = std::min(cone.farDepth, reach / std::max(facing - spread * across(facing), 0.5F));
        const Vec3 side{ across(cone.axis.x), across(cone.axis.y), across(cone.axis.z) };
        for (float from = std::max(cone.nearDepth, 0.0F); from < end;) {
            const float to = std::min(from + std::max(256.0F, from * 0.5F), end);
            Aabb box;
            for (const float depth : { from, to }) {
                const auto centre = eye + cone.axis * depth;
                box.Add(centre + side * (depth * spread));
                box.Add(centre - side * (depth * spread));
            }
            boxes.push_back(box.Grown(kSlack));
            from = to;
        }
    }

    // Openings that take up most of the view get one box around all of it, which lets every caster through.
    inline void AddViews(std::span<const Cone> cones, Vec3 eye, Vec3 forward, float reach, std::vector<Aabb>& boxes)
    {
        if (cones.size() > kMaxViews || std::ranges::any_of(cones, [](const Cone& cone) { return cone.cosine < 0.7F; })) {
            Aabb all;
            all.Add(eye);
            boxes.push_back(all.Grown(reach * 2));
            return;
        }
        for (const auto& cone : cones) AddView(cone, eye, forward, reach, boxes);
    }
}
