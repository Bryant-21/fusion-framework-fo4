#pragma once

#include "fusionframework/precombined/Baked.h"

#include <cstring>
#include <string_view>

namespace fusionframework::precombined::table {
inline bool SameRotation(const Basis& a, const Basis& b)
{
    return (a.c0 - b.c0).Length() < 0.001F && (a.c1 - b.c1).Length() < 0.001F && (a.c2 - b.c2).Length() < 0.001F;
}

inline constexpr std::size_t kRecordBytes = 80, kRecordTranslate = 48, kRecordScale = 60;

inline Place InstancePose(const std::byte* record, Vec3 origin)
{
    Place gpu;
    std::memcpy(&gpu.origin, record + kRecordTranslate, sizeof(Vec3));
    gpu.origin = gpu.origin + origin;
    std::memcpy(&gpu.scale, record + kRecordScale, sizeof(float));
    std::memcpy(&gpu.rotation.c0, record, sizeof(Vec3));
    std::memcpy(&gpu.rotation.c1, record + 16, sizeof(Vec3));
    std::memcpy(&gpu.rotation.c2, record + 32, sizeof(Vec3));
    return gpu;
}

// Local rotations are absent from DrawnShape. Only discard a competing rotation when the expected one is present here.
inline bool OtherRotation(std::span<const std::byte> records, std::size_t i, Vec3 p, float scale, const Basis& rotation)
{
    const auto aligned = [&](std::size_t index) {
        const auto* record = records.data() + index * kRecordBytes;
        Basis basis;
        std::memcpy(&basis.c0, record, sizeof(Vec3));
        std::memcpy(&basis.c1, record + 16, sizeof(Vec3));
        std::memcpy(&basis.c2, record + 32, sizeof(Vec3));
        return SameRotation(basis, rotation);
    };
    if (aligned(i)) return false;
    for (std::size_t j = 0; j < records.size() / kRecordBytes; ++j) {
        if (i == j) continue;
        const auto* record = records.data() + j * kRecordBytes;
        Vec3 other;
        float size;
        std::memcpy(&other, record + kRecordTranslate, sizeof(other));
        std::memcpy(&size, record + kRecordScale, sizeof(size));
        if ((p - other).Length() < 0.06F && std::abs(scale - size) < 0.0005F && aligned(j)) return true;
    }
    return false;
}

inline bool CompleteLevels(std::span<const Block> blocks, std::array<std::uint32_t, 3> levels)
{
    for (const auto& block : blocks) {
        const auto level = std::ranges::find(levels, block.triangles);
        if (level == levels.end()) return false;
        *level = 0;
    }
    return levels == std::array<std::uint32_t, 3>{};
}

inline bool SamePose(const Place& a, const Place& b)
{
    return (a.origin - b.origin).Length() < 0.06F && std::abs(a.scale - b.scale) < 0.0005F && SameRotation(a.rotation, b.rotation);
}

struct Part {
    std::array<std::uint32_t, 3> levels{};
    Place placement;
    Vec3 centre;

    bool At(const Place& other) const { return SamePose(placement, other); }

    bool Fits(const Place& place, const DrawnShape& s) const
    {
        return levels == s.triangles && SameRotation(placement.rotation, place.rotation) &&
               (placement.origin - place.ToWorld(s.at)).Length() < 0.06F && std::abs(placement.scale - place.scale * s.scale) < 0.0005F;
    }
};

struct Shape {
    std::uint32_t vertices = 0, triangles = 0, uniqueVertices = 0;
    std::vector<Part> parts;

    bool InstancedLayout(std::uint32_t nv, std::uint32_t nt, std::uint32_t slot) const
    {
        if (!slot || !nv || uniqueVertices != nv || parts.empty()) return false;
        std::uint64_t padded = 0;
        for (const auto& p : parts)
            for (auto count : p.levels) padded += (std::uint64_t{count} + slot - 1) / slot * slot;
        return padded == nt;
    }

    // Records can change order between loads. Each nonempty LOD has one record at this pose.
    std::vector<std::size_t> Records(std::span<const std::byte> data, Vec3 origin, const Part& part) const
    {
        std::size_t total = 0, wanted = 0;
        for (const auto& p : parts) {
            if (&p != &part && p.At(part.placement)) return {};
            for (auto count : p.levels) total += count != 0;
        }
        for (auto count : part.levels) wanted += count != 0;
        if (data.size() != total * kRecordBytes) return {};
        std::vector<std::size_t> result;
        for (std::size_t i = 0; i < total; ++i)
            if (part.At(InstancePose(data.data() + i * kRecordBytes, origin))) result.push_back(i);
        if (result.size() != wanted) return {};
        return result;
    }

    bool Matches(Vec3 origin, std::uint32_t nv, std::uint32_t nt, const Place& place, std::span<const DrawnShape> shapes) const
    {
        return parts.size() == 1 && vertices == nv && triangles == nt && (origin - parts.front().centre).Length() < 0.02F &&
               std::ranges::any_of(shapes, [&](const DrawnShape& s) { return parts.front().Fits(place, s); });
    }

    // A slot count is rounded up. Only replace that hint when a unique placement agrees with the actual GPU record.
    std::optional<bool> Instance(const Place& gpu, std::size_t records, std::span<const DrawnShape> shapes) const
    {
        std::size_t expected = 0;
        const Part* found = nullptr;
        for (const auto& p : parts) {
            for (auto n : p.levels) expected += n != 0;
            if (p.At(gpu)) {
                if (found) return {};
                found = &p;
            }
        }
        if (!found || expected != records) return {};
        return std::ranges::any_of(shapes, [&](const DrawnShape& s) { return s.triangles == found->levels; });
    }
};

struct Reader {
    std::string_view bytes;
    bool ok = true;

    std::string_view Take(std::size_t n)
    {
        if (n > bytes.size()) {
            ok = false;
            return {};
        }
        auto result = bytes.substr(0, n);
        bytes.remove_prefix(n);
        return result;
    }
    template <class T = std::uint32_t>
    T Get()
    {
        T value{};
        const auto raw = Take(sizeof(T));
        if (ok) std::memcpy(&value, raw.data(), sizeof(T));
        return value;
    }
};

// Multi-placement offsets are source-relative. Only the single-placement case can supply an index range.
inline Shape Placement(Reader r)
{
    r.Take(12);  // Name and vertex descriptor.
    Shape result;
    result.vertices = r.Get();
    result.triangles = r.Get();
    r.Take(8);
    const auto sources = r.Get();
    r.Take(std::size_t{sources} * 8);  // Geometry archive and offset per source.
    std::uint64_t vertices = 0, triangles = 0;
    for (auto i = sources; i && r.ok; --i) {
        const auto nv = r.Get();
        if (!nv || r.Get() != 3) return {};
        Part p;
        std::uint64_t total = 0;
        for (auto& count : p.levels) {
            count = r.Get();
            const auto first = r.Get();
            if (count && first != total * 3) return {};
            total += count;
        }
        const auto copies = r.Get();
        if (!total || total > result.triangles || !copies || copies > r.bytes.size() / 72) return {};
        vertices += std::uint64_t{nv} * copies;
        result.uniqueVertices += nv;
        triangles += total * copies;
        for (auto j = copies; j; --j) {
            r.Take(4);  // Palette scale.
            const auto x = r.Get<Vec3>(), y = r.Get<Vec3>(), z = r.Get<Vec3>();
            p.placement.rotation = {{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}};
            p.placement.origin = r.Get<Vec3>();
            p.placement.scale = r.Get<float>();
            p.centre = r.Get<Vec3>();
            r.Take(4);
            result.parts.push_back(p);
        }
        r.Take(8);
    }
    if (!r.ok || !r.bytes.empty() || vertices != result.vertices || triangles != result.triangles) return {};
    return result;
}

// Keep a slot even for an unsupported shape so that subsequent ordinals never slide over it.
inline std::vector<Shape> Parse(std::string_view file)
{
    constexpr std::string_view magic = "Gamebryo File Format, Version 20.2.0.7\n";
    Reader r{file};
    if (r.Take(magic.size()) != magic || r.Get() != 0x14020007 || r.Get<std::uint8_t>() != 1 || r.Get() != 12) return {};
    const auto count = r.Get();
    if (!count || count > 4096 || r.Get() != 130) return {};
    for (int i = 0; i < 4; ++i) r.Take(r.Get<std::uint8_t>());
    const auto kinds = r.Get<std::uint16_t>();
    if (kinds > count) return {};
    std::vector<std::string_view> names(kinds);
    for (auto& name : names) name = r.Take(r.Get());
    struct Block {
        std::string_view type, data;
        std::uint32_t size;
    };
    std::vector<Block> blocks(count);
    for (auto& b : blocks) {
        const auto type = r.Get<std::uint16_t>();
        if (type >= kinds) return {};
        b.type = names[type];
    }
    for (auto& b : blocks) b.size = r.Get();
    const auto strings = r.Get();
    r.Get();
    if (strings > file.size() / 4) return {};
    for (auto i = strings; i && r.ok; --i) r.Take(r.Get());
    r.Take(std::size_t{r.Get()} * 4);
    for (auto& b : blocks) b.data = r.Take(b.size);
    if (!r.ok || r.Get() != 1 || r.Get() != 0 || !r.ok || !r.bytes.empty()) return {};
    std::vector<Shape> result;
    for (const auto& b : blocks) {
        if (b.type != "BSTriShape" && b.type != "BSMeshLODTriShape") continue;
        Reader shape{b.data};
        shape.Get();
        if (shape.Get() != 1) return {};
        const auto extra = shape.Get();
        if (!shape.ok || extra >= count || blocks[extra].type != "BSPackedCombinedSharedGeomDataExtra") return {};
        result.push_back(Placement({blocks[extra].data}));
    }
    return result;
}
}
