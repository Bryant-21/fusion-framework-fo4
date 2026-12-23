#pragma once

#include "fusionframework/precombined/Geometry.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <span>
#include <vector>

// The separate pieces of a cell's merged collision mesh (hknpCompressedMeshShape), read straight from its data: no engine
// call says which triangles belong to what. Triangles that share a corner are one piece; a convex shape kept whole in the
// mesh is one of its own. Engine-free, so the host tests read the game's own files with it.
namespace fusionframework::precombined {

class MeshIndex {
public:
    // `shape`: hknpCompressedMeshShape (+0x12 key bits, +0x60 data). `origin`: its body's place, game units.
    MeshIndex(const void* shape, Vec3 origin) : MeshIndex(shape)
    {
        for (auto& v : vertices_) v = v + origin;
        Join();
    }

    // The shape keys of every piece that stands wholly inside `boxes` of `place`. One corner outside (the road, rubble
    // against a post) and the piece stays. Panels of a fence that meet share corners and so are one piece; when no whole
    // piece is inside, its triangles that are will do.
    std::vector<std::uint32_t> Inside(const Place& place, std::span<const Aabb> boxes, float slack) const
    {
        std::vector<Aabb> grown;
        Aabb around;
        for (const auto& box : boxes) {
            grown.push_back(box.Grown(slack / place.scale));
            const auto world = place.Around(grown.back());
            around.Add(world.min);
            around.Add(world.max);
        }
        const auto holds = [&](const Part& part) {
            for (std::uint32_t v = part.first; v < part.first + part.count; ++v) {
                if (!around.Holds(vertices_[v])) return false;
                const Vec3 local = place.ToLocal(vertices_[v]);
                if (!std::ranges::any_of(grown, [&](const Aabb& box) { return box.Holds(local); })) return false;
            }
            return true;
        };
        std::vector<std::uint32_t> keys, loose;
        for (const auto& piece : pieces_) {
            if (!around.Meets(piece.bounds)) continue;
            const std::span parts(order_.data() + piece.first, piece.count);
            const auto before = loose.size();
            for (const auto i : parts)
                if (holds(parts_[i])) loose.push_back(parts_[i].key);
            if (loose.size() - before == piece.count) keys.insert(keys.end(), loose.begin() + static_cast<std::ptrdiff_t>(before), loose.end());
        }
        if (keys.empty()) return loose;
        return keys;
    }

    void ForEachTriangle(const Aabb& around, auto&& visit) const
    {
        for (const auto& piece : pieces_) {
            if (!around.Meets(piece.bounds)) continue;
            for (const auto i : std::span(order_).subspan(piece.first, piece.count)) {
                const auto& part = parts_[i];
                if (part.count != 3 || !around.Holds(vertices_[part.first])) continue;
                visit(part.key, std::array{vertices_[part.first], vertices_[part.first + 1], vertices_[part.first + 2]});
            }
        }
    }

    // The box of every triangle of `shape`, in its own frame.
    static std::vector<Aabb> Boxes(const void* shape)
    {
        const MeshIndex index(shape);
        std::vector<Aabb> boxes;
        for (const auto& part : index.parts_) {
            auto& box = boxes.emplace_back();
            for (std::uint32_t v = part.first; v < part.first + part.count; ++v) box.Add(index.vertices_[v]);
        }
        return boxes;
    }

    std::size_t Parts() const { return parts_.size(); }
    std::size_t Pieces() const { return pieces_.size(); }

private:
    explicit MeshIndex(const void* shape) : keyBits_(Read<std::uint8_t>(shape, 0x12))
    {
        const auto* data = Read<const std::byte*>(shape, 0x60);
        const int sections = Read<std::int32_t>(data, 0x58);
        for (int s = 0; s < sections; ++s) ReadSection(data, s);
    }

    // A triangle or a convex shape.
    struct Part {
        std::uint32_t key, first, count;
    };
    struct Piece {
        std::uint32_t first = 0, count = 0;
        Aabb bounds;
    };

    template <class T>
    static T Read(const void* at, std::size_t offset)
    {
        T value;
        std::memcpy(&value, static_cast<const std::byte*>(at) + offset, sizeof(T));
        return value;
    }

    static Vec3 Decode(std::uint32_t v, Vec3 base, Vec3 scale)
    {
        return {base.x + scale.x * static_cast<float>(v & 0x7FF), base.y + scale.y * static_cast<float>(v >> 11 & 0x7FF), base.z + scale.z * static_cast<float>(v >> 22)};
    }

    static Vec3 Decode(std::uint64_t v, Vec3 lo, Vec3 hi)
    {
        return {lo.x + (hi.x - lo.x) * static_cast<float>(v & 0x1FFFFF) / 2097151.0F, lo.y + (hi.y - lo.y) * static_cast<float>(v >> 21 & 0x1FFFFF) / 2097151.0F,
            lo.z + (hi.z - lo.z) * static_cast<float>(v >> 42) / 4194303.0F};
    }

    // The bounds of node `wanted` of a section's tree (4 bytes a node: three axes, then the child's offset | 1, or a leaf).
    static Aabb Leaf(const std::byte* section, std::uint8_t wanted)
    {
        const auto* nodes = Read<const std::uint8_t*>(section, 0x00);
        Aabb box{Read<Vec3>(section, 0x10), Read<Vec3>(section, 0x20)};
        const auto shrink = [](float& lo, float& hi, std::uint8_t packed) {
            const float extent = hi - lo, from = static_cast<float>(packed >> 4), to = static_cast<float>(packed & 0xF);
            const float low = lo + from * from * extent / 226.0F;
            hi -= to * to * extent / 226.0F;
            lo = low;
        };
        const int count = Read<std::int32_t>(section, 0x08);
        for (int at = 0; at < count;) {
            const auto* node = nodes + at * 4;
            shrink(box.min.x, box.max.x, node[0]);
            shrink(box.min.y, box.max.y, node[1]);
            shrink(box.min.z, box.max.z, node[2]);
            if (at == wanted || !(node[3] & 1)) break;
            const int right = at + (node[3] & 0xFE);
            at = wanted >= right ? right : at + 1;
        }
        return box;
    }

    void Add(std::uint32_t key, std::initializer_list<Vec3> corners)
    {
        parts_.push_back({key, static_cast<std::uint32_t>(vertices_.size()), static_cast<std::uint32_t>(corners.size())});
        for (const auto v : corners) vertices_.push_back(v * kHavokToGame);
    }

    void ReadSection(const std::byte* data, int index)
    {
        const auto* section = Read<const std::byte*>(data, 0x50) + static_cast<std::size_t>(index) * 0x60;
        const auto range = Read<std::uint32_t>(section, 0x4C);
        // 256 packed vertices do not fit the range's low byte; the count is then in a byte of its own.
        const auto own = Read<std::uint8_t>(section, 0x58);
        const std::uint32_t packedCount = own ? own : range & 0xFF;
        const auto* packed = Read<const std::uint32_t*>(data, 0x80) + Read<std::uint32_t>(section, 0x48);
        const auto* indices = Read<const std::uint16_t*>(data, 0x70) + (range >> 8);
        const auto* shared = Read<const std::uint64_t*>(data, 0x90) + (static_cast<std::size_t>(Read<std::uint8_t>(section, 0x5C)) << 16);
        const auto lo = Read<Vec3>(data, 0x20), hi = Read<Vec3>(data, 0x30);
        const auto vertex = [&](std::uint8_t i) {
            return i < packedCount ? Decode(packed[i], Read<Vec3>(section, 0x30), Read<Vec3>(section, 0x3C)) : Decode(shared[indices[i - packedCount]], lo, hi);
        };
        const auto primitives = Read<std::uint32_t>(section, 0x50);
        const auto* quads = Read<const std::uint8_t*>(data, 0x60) + static_cast<std::size_t>(primitives >> 8) * 4;
        for (std::uint32_t p = 0; p < (primitives & 0xFF); ++p) {
            const std::uint8_t* q = quads + p * 4;
            const auto key = [&](std::uint32_t half) {
                const std::uint32_t k = static_cast<std::uint32_t>(index) << 8 | p << 1 | half;
                return ((k + 1) << (32 - keyBits_)) - 1;
            };
            if (q[0] == 0xDE && q[1] == 0xAD && q[2] == 0xDE && q[3] == 0xAD) continue;
            if (q[1] == q[2] && q[2] == q[3]) {
                // A convex shape: a header and its first vertex among the shared indices.
                const std::uint16_t header = indices[q[0] - packedCount], first = indices[q[0] - packedCount + 1];
                const std::uint32_t count = std::min(header >> 8, 0x70);
                const Aabb leaf = Leaf(section, q[1]);
                const Vec3 size = leaf.max - leaf.min;
                const auto start = static_cast<std::uint32_t>(vertices_.size());
                for (std::uint32_t v = 0; v < count; ++v) {
                    Vec3 at;
                    switch (header >> 4 & 3) {
                    case 0: at = Decode(shared[first + v], lo, hi); break;
                    case 1:
                        at = Decode(static_cast<std::uint32_t>(shared[first + v / 2] >> (v % 2 ? 0 : 32)), leaf.min,
                            {size.x / 2047.0F, size.y / 2047.0F, size.z / 1023.0F});
                        break;
                    default: {
                        const auto w = static_cast<std::uint32_t>(shared[first + v / 4] >> (48 - 16 * (v % 4)) & 0xFFFF);
                        at = {leaf.min.x + size.x * static_cast<float>(w & 0x1F) / 31.0F, leaf.min.y + size.y * static_cast<float>(w >> 5 & 0x1F) / 31.0F,
                            leaf.min.z + size.z * static_cast<float>(w >> 10) / 63.0F};
                    }
                    }
                    vertices_.push_back(at * kHavokToGame);
                }
                parts_.push_back({key(0), start, count});
                continue;
            }
            const Vec3 a = vertex(q[0]), c = vertex(q[2]);
            Add(key(0), {a, vertex(q[1]), c});
            if (q[2] != q[3]) Add(key(1), {a, c, vertex(q[3])});
        }
    }

    void Join()
    {
        std::vector<std::uint32_t> parent(parts_.size());
        for (std::uint32_t i = 0; i < parent.size(); ++i) parent[i] = i;
        const auto find = [&](std::uint32_t i) {
            while (parent[i] != i) i = parent[i] = parent[parent[i]];
            return i;
        };
        std::map<std::array<long, 3>, std::uint32_t> corners;
        for (std::uint32_t i = 0; i < parts_.size(); ++i) {
            for (std::uint32_t v = parts_[i].first; v < parts_[i].first + parts_[i].count; ++v) {
                const Vec3 p = vertices_[v];
                const auto [it, isNew] = corners.try_emplace({std::lround(p.x * 8), std::lround(p.y * 8), std::lround(p.z * 8)}, i);
                if (!isNew) parent[find(i)] = find(it->second);
            }
        }
        std::map<std::uint32_t, std::vector<std::uint32_t>> members;
        for (std::uint32_t i = 0; i < parts_.size(); ++i) members[find(i)].push_back(i);
        for (const auto& [_, list] : members) {
            Piece piece{static_cast<std::uint32_t>(order_.size()), static_cast<std::uint32_t>(list.size()), {}};
            for (const auto i : list) {
                order_.push_back(i);
                for (std::uint32_t v = parts_[i].first; v < parts_[i].first + parts_[i].count; ++v) piece.bounds.Add(vertices_[v]);
            }
            pieces_.push_back(piece);
        }
    }

    std::uint8_t keyBits_;
    std::vector<Vec3> vertices_;
    std::vector<Part> parts_;
    std::vector<std::uint32_t> order_;
    std::vector<Piece> pieces_;
};
}
