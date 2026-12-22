#pragma once

#include "fusionframework/precombined/Geometry.h"

#include <optional>

#include <cstdint>
#include <limits>
#include <string>
#include <string_view>

namespace fusionframework::precombined::previs {
struct Opening {
    Vec3 centre;
    float radius;
    Vec3 up{};

    static std::optional<Opening> ForRemoval(const Place& place, const Aabb& bounds)
    {
        const auto half = bounds.Half() * place.scale;
        // Measure locally so rotating a narrow pole cannot turn it into a broad occluder.
        if ((half.x >= 32) + (half.y >= 32) + (half.z >= 32) < 2) return {};
        return Opening{place.ToWorld(bounds.Centre()), half.Length()};
    }
};

// Havok's hit tag is the lowercase material name's CRC32 with an initial value of zero and no final XOR.
consteval std::uint32_t MaterialTag(std::string_view lowercase)
{
    std::uint32_t crc = 0;
    for (const char c : lowercase) {
        crc ^= static_cast<unsigned char>(c);
        for (int bit = 0; bit < 8; ++bit) crc = (crc >> 1) ^ ((crc & 1) ? 0xEDB88320u : 0);
    }
    return crc;
}

constexpr bool Opaque(std::uint64_t tag)
{
    constexpr std::uint32_t materials[]{
        MaterialTag("stone"), MaterialTag("stonebroken"), MaterialTag("stoneheavy"), MaterialTag("brick"), MaterialTag("concrete"),
        MaterialTag("metalsolid"), MaterialTag("metalheavy"), MaterialTag("metal"), MaterialTag("metallight"), MaterialTag("metalhollow"),
        MaterialTag("wood"), MaterialTag("woodlight"), MaterialTag("woodheavy"), MaterialTag("materialwoodboard")};
    return std::ranges::find(materials, tag) != std::end(materials);
}

inline constexpr float kUnbounded = std::numeric_limits<float>::infinity();

struct Cone {
    Vec3 axis, side;
    float nearDepth, slope, cosine;
    float farDepth = kUnbounded;

    bool AtOpening() const { return cosine == 0; }

    static std::optional<Cone> Through(Vec3 eye, Vec3 forward, Opening hole)
    {
        const Vec3 delta = hole.centre - eye;
        const float distance = delta.Length();
        // Leave half a radius for the camera to cross the lip of a walkable wall breach.
        const float clearance = hole.up.Length() > 0 ? hole.radius * 1.5F : hole.radius;
        if (distance > 4096 || (distance > clearance && Dot(delta, forward) + hole.radius < 0)) return {};
        const float slope = hole.radius / std::max(distance, 1.0F);
        const auto axis = distance > 1 ? delta * (1 / distance) : forward;
        // The ray grazes a sphere. Radius / distance is the sine of its half-angle.
        const float cosine = distance <= clearance ? 0 : std::sqrt(1 - slope * slope);
        return Cone{axis, Cross(axis, hole.up), distance - hole.radius, slope, cosine};
    }

    float BackingDepth(float radius, auto&& visible, auto&& opaqueFraction) const
    {
        const float distance = nearDepth + radius;
        if (distance < std::max(2.0F, radius * 0.5F)) return kUnbounded;
        // Start just in front of the cut. A stair or railing near the camera can hide the actual backing.
        const float front = distance - 2, end = distance + 256;
        const Vec3 centre = axis * end;
        const auto first = opaqueFraction(axis * front, centre);
        if (!first) return kUnbounded;
        float nearest = front + *first * (end - front), farthest = nearest;
        // Repeated hits can be on different faces of the same opening. Check the same backing plane for each.
        const float start = std::max(0.0F, nearest - 6);
        const float sideLength = side.Length();
        const bool breach = sideLength > 0.01F;
        const auto right = breach ? Normal(side) :
            Normal(Cross(axis, std::abs(axis.z) < 0.95F ? Vec3{0, 0, 1} : Vec3{1, 0, 0}));
        const float step = slope * end * 0.5F;
        // panel.rs cuts an octagon. The padded search cone can extend past a solid wall at close range.
        const auto horizontal = right * (step / std::max(1.0F, (1.4F / 0.92F) * sideLength));
        const auto vertical = Cross(right, axis) * (breach ? step * (1.32F * 0.98F / 1.4F) : step);
        for (int y = -2; y <= 2; ++y) {
            for (int x = -2; x <= 2; ++x) {
                if (!x && !y) continue;
                const float bevel = breach && std::abs(x) == 2 && std::abs(y) == 2 ? 0.8F : 1.0F;
                const auto ray = centre + (horizontal * static_cast<float>(x) + vertical * static_cast<float>(y)) * bevel;
                const auto hit = opaqueFraction(ray * (start / end), ray);
                if (!hit && (std::abs(x) == 2 || std::abs(y) == 2) && !visible(ray)) continue;
                if (!hit) return kUnbounded;
                const float depth = start + *hit * (end - start);
                nearest = std::min(nearest, depth);
                farthest = std::max(farthest, depth);
                if (farthest - nearest > 64) return kUnbounded;
            }
        }
        return farthest + 16;
    }

    bool Meets(Vec3 relative, float radius) const
    {
        const float depth = Dot(relative, axis);
        if (depth - radius > farDepth) return false;
        if (AtOpening()) return true;
        if (depth + radius < nearDepth) return false;
        // The wall cutter is 1.32 times taller than it is wide. Other openings have a zero side vector.
        if (std::abs(Dot(relative, side)) * cosine > depth * slope / 1.32F + radius) return false;
        const float reach = depth * slope + radius;
        return reach > 0 && (Dot(relative, relative) - depth * depth) * (cosine * cosine) <= reach * reach;
    }
};

// The native camera pass expands a plugin ID to every loaded plugin with the same local ID.
constexpr unsigned VisibilityKey(unsigned id)
{
    const auto index = id >> 24;
    return !index || index == 0xFD ? id : (id & 0xFFFFFF) | 0x1000000;
}

struct Metrics {
    bool active;
    unsigned added, micros, limited, probeMicros;
};

// FusionFramework_GetPreVisV1. Use a stable address per owner. Zero openings closes one ID.
// The service copies the array during Set. Reset only clears this owner's openings.
struct Service {
    void (*Set)(const void* owner, std::uint64_t id, const Opening* holes, std::size_t count);
    void (*Reset)(const void* owner);
    Metrics (*Stats)();
};
}
