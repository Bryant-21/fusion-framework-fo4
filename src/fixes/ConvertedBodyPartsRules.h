#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// The segments of a person's mesh by body part, as the human body part data numbers them. The numbers match BACUP's
// `body_part_segments.rs`.
namespace fusionfixes::convertedbodyparts::rules {
enum Part : std::uint32_t { kHead = 1, kRightArm, kTorso, kLeftArm, kRightLeg, kLeftLeg, kParts };

// Of the left sleeve with the Pip-Boy off and on; the game hides one of the two by these numbers.
constexpr std::uint32_t kSleeve = 60, kSleeveUnderPipboy = 160;
constexpr std::uint32_t kNone = 0xFFFFFFFF;

struct Segment {
    std::uint32_t start = 0;  // index, not triangle
    std::uint32_t triangles = 0;
    std::uint32_t parent = kNone;
    std::uint32_t children = 0;
    std::uint32_t disabled = 0;
};
static_assert(sizeof(Segment) == 20);

struct SegmentInfo {
    std::uint32_t user = 0;
    std::uint32_t bone = kNone;
    std::array<float, 8> cuts{ 3.402823466e+38F, 3.402823466e+38F, 3.402823466e+38F, 3.402823466e+38F, 3.402823466e+38F, 3.402823466e+38F,
        3.402823466e+38F, 3.402823466e+38F };
};
static_assert(sizeof(SegmentInfo) == 40);

struct Influence {
    std::uint8_t bone = 0;
    float weight = 0;
};
using Vertex = std::array<Influence, 4>;

struct Layout {
    std::vector<std::uint16_t> indices;
    std::vector<Segment> segments;    // each part, followed by its children
    std::vector<std::uint32_t> first;  // where each part is in `segments`
    std::vector<SegmentInfo> infos;   // one per segment; empty without sleeves
};

// Creatures have the same bone names and body part numbers of their own.
inline bool IsConvertedPersonMesh(std::string_view path)
{
    std::string lower(path);
    std::ranges::transform(lower, lower.begin(), [](char c) { return c == '/' ? '\\' : c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (const auto meshes = lower.rfind("meshes\\"); meshes != std::string::npos) lower.erase(0, meshes + 7);
    return (lower.starts_with("fnv\\") || lower.starts_with("fo3\\")) && !lower.contains("\\creatures\\");
}

inline Part PartOf(std::string_view bone)
{
    std::string name(bone);
    std::ranges::transform(name, name.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    if (name.contains("collarbone")) return kTorso;
    if (name.starts_with("rarm_")) return kRightArm;
    if (name.starts_with("larm_")) return kLeftArm;
    if (name.starts_with("rleg_")) return kRightLeg;
    if (name.starts_with("lleg_")) return kLeftLeg;
    return name.starts_with("head") ? kHead : kTorso;
}

// Nothing when every triangle already lies in the segment of its part, or the mesh does not hold together.
inline std::optional<Layout> Rebuild(std::span<const std::uint16_t> indices, std::span<const Vertex> vertices, std::span<const Part> bones,
    std::span<const Segment> segments, std::span<const std::uint32_t> first, std::span<const SegmentInfo> infos)
{
    const auto triangles = indices.size() / 3;
    std::vector<std::uint32_t> now(triangles, kNone), sleeve(triangles, 0);
    std::uint32_t sleeveBone = kNone;
    for (std::size_t part = 0; part < first.size(); ++part) {
        if (first[part] >= segments.size()) return std::nullopt;
        for (std::size_t at = first[part]; at <= first[part] + std::size_t{ segments[first[part]].children }; ++at) {
            if (at >= segments.size()) return std::nullopt;
            const auto& segment = segments[at];
            const auto from = std::size_t{ segment.start } / 3;
            if (from + segment.triangles > triangles) return std::nullopt;
            const auto user = at != first[part] && at < infos.size() ? infos[at].user : 0;
            for (auto triangle = from; triangle < from + segment.triangles; ++triangle) {
                now[triangle] = static_cast<std::uint32_t>(part);
                if (user == kSleeve || user == kSleeveUnderPipboy) sleeve[triangle] = user, sleeveBone = infos[at].bone;
            }
        }
    }

    std::array<std::vector<std::uint16_t>, kParts> parts;
    std::vector<std::uint16_t> sleeves, sleevesUnderPipboy;
    bool moved = false;
    for (std::size_t triangle = 0; triangle < triangles; ++triangle) {
        const auto corners = indices.subspan(triangle * 3, 3);
        std::array<float, kParts> weights{};
        for (const auto corner : corners) {
            if (corner >= vertices.size()) return std::nullopt;
            for (const auto& [bone, weight] : vertices[corner])
                if (weight > 0) weights[bone < bones.size() ? bones[bone] : kTorso] += weight;
        }
        std::uint32_t part = kTorso;
        for (std::uint32_t other = 0; other < kParts; ++other)
            if (weights[other] > weights[part]) part = other;
        if (sleeve[triangle]) part = kLeftArm;
        moved |= now[triangle] != part;
        auto& list = sleeve[triangle] == kSleeve ? sleeves : sleeve[triangle] ? sleevesUnderPipboy : parts[part];
        list.insert(list.end(), corners.begin(), corners.end());
    }
    if (!moved) return std::nullopt;

    Layout out;
    out.indices.reserve(indices.size());
    const auto add = [&out](std::span<const std::uint16_t> list, std::uint32_t parent) {
        out.segments.push_back({ static_cast<std::uint32_t>(out.indices.size()), static_cast<std::uint32_t>(list.size() / 3), parent });
        out.indices.insert(out.indices.end(), list.begin(), list.end());
    };
    const bool sleeved = !sleeves.empty() || !sleevesUnderPipboy.empty();
    for (std::uint32_t part = 0; part < kParts; ++part) {
        const auto at = static_cast<std::uint32_t>(out.segments.size());
        out.first.push_back(at);
        if (sleeved) out.infos.push_back({ part });
        if (!sleeved || part != kLeftArm) {
            add(parts[part], kNone);
            continue;
        }
        // The game draws only the children of a segment that has any.
        out.segments.push_back({ static_cast<std::uint32_t>(out.indices.size()) });
        const std::pair<std::span<const std::uint16_t>, SegmentInfo> children[]{
            { parts[part], { part } }, { sleeves, { kSleeve, sleeveBone } }, { sleevesUnderPipboy, { kSleeveUnderPipboy, sleeveBone } } };
        for (const auto& [list, info] : children) {
            if (list.empty()) continue;
            add(list, at);
            out.infos.push_back(info);
            ++out.segments[at].children;
            out.segments[at].triangles += static_cast<std::uint32_t>(list.size() / 3);
        }
    }
    return out;
}
}
