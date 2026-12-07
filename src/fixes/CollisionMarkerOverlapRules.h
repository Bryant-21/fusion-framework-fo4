#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace fusionfixes::markeroverlap {
struct Vec3 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

// BGSPrimitive::PRIMITIVE_TYPE values that TESObjectREFR::InitHavokForCollisionObject gives a body: a box takes the
// radii as half extents, a sphere radii.x, a plane a box of (radii.x, 0.01, radii.z). Lines and ellipsoids get none.
enum PrimitiveType : std::uint32_t {
    kBox = 1,
    kSphere = 2,
    kPlane = 3,
};

struct Marker {
    std::uint32_t type = 0;
    Vec3 radii;
    Vec3 center;  // the marker 3D's world translation
    float rotate[3][3]{ { 1.0F, 0.0F, 0.0F }, { 0.0F, 1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F } };  // NiMatrix3: world = rotate * local
};

struct Standing {
    Vec3 base;
    float height = 0.0F;
    float radius = 0.0F;
};

inline bool HasBody(std::uint32_t a_type)
{
    return a_type == kBox || a_type == kSphere || a_type == kPlane;
}

inline float Distance(const Marker& a_marker, const Vec3& a_point)
{
    const float d[3]{ a_point.x - a_marker.center.x, a_point.y - a_marker.center.y, a_point.z - a_marker.center.z };
    if (a_marker.type == kSphere)
        return std::max(0.0F, std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]) - a_marker.radii.x);
    const float half[3]{ a_marker.radii.x, a_marker.type == kPlane ? 0.01F : a_marker.radii.y, a_marker.radii.z };
    float outside = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float local = d[0] * a_marker.rotate[0][axis] + d[1] * a_marker.rotate[1][axis] + d[2] * a_marker.rotate[2][axis];
        const float excess = std::max(0.0F, std::fabs(local) - half[axis]);
        outside += excess * excess;
    }
    return std::sqrt(outside);
}

// Sampled along the capsule's axis: close enough for "does the actor stand in it", cheap enough to run on every load.
inline bool Overlaps(const Marker& a_marker, const Standing& a_actor)
{
    if (!HasBody(a_marker.type))
        return false;
    constexpr int kSteps = 8;
    for (int step = 0; step <= kSteps; ++step) {
        const Vec3 point{ a_actor.base.x, a_actor.base.y, a_actor.base.z + a_actor.height * static_cast<float>(step) / kSteps };
        if (Distance(a_marker, point) <= a_actor.radius)
            return true;
    }
    return false;
}

// The marker is the actor's floor, not a cage: just below its feet is inside the marker and just above is not.
// Converted content can stand an emplaced actor on one inside the model it rises out of.
inline bool StandsOn(const Marker& a_marker, const Vec3& a_feet, float a_tolerance)
{
    return HasBody(a_marker.type) && Distance(a_marker, { a_feet.x, a_feet.y, a_feet.z - a_tolerance }) == 0.0F &&
           Distance(a_marker, { a_feet.x, a_feet.y, a_feet.z + a_tolerance }) > 0.0F;
}

// A ref's bound box as TESObjectREFR::GetBoundMin/Max give it (local to its 3D, unscaled) and its 3D's world transform.
struct Placed {
    Vec3 boundMin;
    Vec3 boundMax;
    Vec3 translate;
    float rotate[3][3]{ { 1.0F, 0.0F, 0.0F }, { 0.0F, 1.0F, 0.0F }, { 0.0F, 0.0F, 1.0F } };  // NiMatrix3: world = rotate * local
    float scale = 1.0F;
};

inline bool Encloses(const Placed& a_ref, const Vec3& a_point)
{
    if (a_ref.scale <= 0.0F)
        return false;
    const float d[3]{ a_point.x - a_ref.translate.x, a_point.y - a_ref.translate.y, a_point.z - a_ref.translate.z };
    const float low[3]{ a_ref.boundMin.x, a_ref.boundMin.y, a_ref.boundMin.z };
    const float high[3]{ a_ref.boundMax.x, a_ref.boundMax.y, a_ref.boundMax.z };
    for (int axis = 0; axis < 3; ++axis) {
        const float local = (d[0] * a_ref.rotate[0][axis] + d[1] * a_ref.rotate[1][axis] + d[2] * a_ref.rotate[2][axis]) / a_ref.scale;
        if (local < low[axis] - 1.0F || local > high[axis] + 1.0F)
            return false;
    }
    return true;
}

// From the actor's bound box: the narrower half width, so a long creature does not claim markers beside it. An actor
// without bounds counts as human-sized.
inline Standing FromBounds(const Vec3& a_position, const Vec3& a_boundMin, const Vec3& a_boundMax)
{
    const float height = a_boundMax.z - a_boundMin.z;
    const float radius = std::min(a_boundMax.x - a_boundMin.x, a_boundMax.y - a_boundMin.y) * 0.5F;
    if (height < 1.0F || radius < 1.0F)
        return { a_position, 128.0F, 32.0F };
    return { a_position, height, radius };
}

// The floor actors `a_resolve` still finds loaded, in list order. The rest leave the list, so once every actor that stood
// on a marker has unloaded, refs that load stop checking for them.
template <class Id, class Resolve>
auto LoadedFloorActors(std::vector<Id>& a_ids, Resolve&& a_resolve)
{
    std::vector<decltype(a_resolve(Id{}))> loaded;
    std::erase_if(a_ids, [&](Id a_id) {
        const auto actor = a_resolve(a_id);
        if (actor)
            loaded.push_back(actor);
        return !actor;
    });
    return loaded;
}
}
