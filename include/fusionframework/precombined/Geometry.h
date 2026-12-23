#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <span>

// Engine-free: host tests build on this. Shared by the precombined service (fusionframework/Precombined.h) and its users.
namespace fusionframework::precombined {

struct Vec3 {
    float x = 0, y = 0, z = 0;

    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    float Length() const { return std::sqrt(x * x + y * y + z * z); }
};

inline float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 Cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline Vec3 Normal(Vec3 v)
{
    const float length = v.Length();
    return length > 1e-6F ? v * (1.0F / length) : Vec3{0, 0, 1};
}

inline constexpr float kGameToHavok = 1.0F / 69.99125F;
inline constexpr float kHavokToGame = 69.99125F;

struct Aabb {
    Vec3 min{1e9F, 1e9F, 1e9F}, max{-1e9F, -1e9F, -1e9F};

    void Add(Vec3 p)
    {
        min = {std::min(min.x, p.x), std::min(min.y, p.y), std::min(min.z, p.z)};
        max = {std::max(max.x, p.x), std::max(max.y, p.y), std::max(max.z, p.z)};
    }
    Aabb Grown(float by) const { return {min - Vec3{by, by, by}, max + Vec3{by, by, by}}; }
    bool Holds(Vec3 p) const { return p.x >= min.x && p.y >= min.y && p.z >= min.z && p.x <= max.x && p.y <= max.y && p.z <= max.z; }
    bool Meets(const Aabb& o) const
    {
        return min.x <= o.max.x && max.x >= o.min.x && min.y <= o.max.y && max.y >= o.min.y && min.z <= o.max.z && max.z >= o.min.z;
    }
    Vec3 Centre() const { return (min + max) * 0.5F; }
    Vec3 Half() const { return (max - min) * 0.5F; }
};

// Columns are the axes in the world.
struct Basis {
    Vec3 c0{1, 0, 0}, c1{0, 1, 0}, c2{0, 0, 1};

    Vec3 Apply(Vec3 v) const { return c0 * v.x + c1 * v.y + c2 * v.z; }
    Vec3 ApplyInverse(Vec3 v) const { return {Dot(c0, v), Dot(c1, v), Dot(c2, v)}; }
};

// A reference's angles as the engine turns its model: X(-x) Y(-y) Z(-z) (checked against the precombines' own matrices).
inline Basis RefRotation(Vec3 a)
{
    const float cx = std::cos(a.x), sx = std::sin(a.x), cy = std::cos(a.y), sy = std::sin(a.y), cz = std::cos(a.z), sz = std::sin(a.z);
    const auto turn = [&](Vec3 v) {
        const Vec3 z{v.x * cz + v.y * sz, -v.x * sz + v.y * cz, v.z};
        const Vec3 y{z.x * cy - z.z * sy, z.y, z.x * sy + z.z * cy};
        return Vec3{y.x, y.y * cx + y.z * sx, -y.y * sx + y.z * cx};
    };
    return {turn({1, 0, 0}), turn({0, 1, 0}), turn({0, 0, 1})};
}

// The angles RefRotation turns into `r`.
inline Vec3 RefAngles(const Basis& r)
{
    return {std::atan2(r.c2.y, r.c2.z), std::asin(std::clamp(-r.c2.x, -1.0F, 1.0F)), std::atan2(r.c1.x, r.c0.x)};
}

// Where a model stands in the world.
struct Place {
    Vec3 origin;
    Basis rotation;
    float scale = 1;

    Vec3 ToWorld(Vec3 local) const { return origin + rotation.Apply(local * scale); }
    Vec3 ToLocal(Vec3 world) const { return rotation.ApplyInverse(world - origin) * (1.0F / scale); }
    // Where something placed by `local` in this one's frame stands.
    Place Of(const Place& local) const
    {
        const auto turned = [&](Vec3 axis) { return rotation.Apply(axis); };
        return {ToWorld(local.origin), {turned(local.rotation.c0), turned(local.rotation.c1), turned(local.rotation.c2)}, scale * local.scale};
    }
    Aabb Around(const Aabb& local) const
    {
        Aabb out;
        for (int i = 0; i < 8; ++i)
            out.Add(ToWorld({i & 1 ? local.max.x : local.min.x, i & 2 ? local.max.y : local.min.y, i & 4 ? local.max.z : local.min.z}));
        return out;
    }
};

}
