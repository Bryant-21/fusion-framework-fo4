#pragma once
#include "fusionframework/precombined/Baked.h"

#include <cstring>
#include <string>
#include <string_view>

// The drawn shapes of a Fallout 4 model file, as a cell's merged meshes hold them. Engine-free.
namespace fusionframework::precombined {
namespace model {
struct Reader {
    std::span<const std::byte> bytes;
    std::size_t at = 0;
    bool ok = true;

    std::string_view Text(std::size_t size)
    {
        if (size > bytes.size() - at) {
            ok = false;
            return {};
        }
        const std::string_view text(reinterpret_cast<const char*>(bytes.data() + at), size);
        at += size;
        return text;
    }
    template <class T>
    T Get()
    {
        T value{};
        const auto raw = Text(sizeof(T));
        if (ok) std::memcpy(&value, raw.data(), sizeof(T));
        return value;
    }
    Vec3 GetVec()
    {
        const auto x = Get<float>(), y = Get<float>();
        return {x, y, Get<float>()};
    }
};

inline float Half(std::uint16_t h)
{
    const int exponent = h >> 10 & 0x1F, mantissa = h & 0x3FF;
    const float size = exponent ? std::ldexp(static_cast<float>(mantissa | 0x400), exponent - 25) : std::ldexp(static_cast<float>(mantissa), -24);
    return h & 0x8000 ? -size : size;
}
}

// In the model's frame; the root's own transform is the reference's to set. Empty when the bytes are no such model.
// Left out: hidden shapes, editor markers, skinned shapes and those another shader than the lighting one draws.
inline std::vector<DrawnShape> LitShapes(std::span<const std::byte> file)
{
    using model::Reader;
    constexpr std::string_view kMagic = "Gamebryo File Format, Version 20.2.0.7\n";
    constexpr std::uint32_t kHidden = 1;
    Reader r{file};
    if (r.Text(kMagic.size()) != kMagic) return {};
    r.Text(4 + 1 + 4);
    const auto count = r.Get<std::uint32_t>();
    if (r.Get<std::uint32_t>() != 130 || count > file.size()) return {};
    for (int i = 0; i < 4; ++i) r.Text(r.Get<std::uint8_t>());
    std::vector<std::string_view> kinds(r.Get<std::uint16_t>());
    for (auto& kind : kinds) kind = r.Text(r.Get<std::uint32_t>());
    std::vector<std::string_view> types(count);
    for (auto& type : types)
        if (const auto index = r.Get<std::uint16_t>() & 0x7FFFU; index < kinds.size()) type = kinds[index];
    std::vector<std::uint32_t> sizes(count);
    for (auto& size : sizes) size = r.Get<std::uint32_t>();
    const auto texts = r.Get<std::uint32_t>();
    r.Get<std::uint32_t>();
    if (!r.ok || texts > file.size() / 4) return {};
    std::vector<std::string_view> strings(texts);
    for (auto& string : strings) string = r.Text(r.Get<std::uint32_t>());
    r.Text(std::size_t{r.Get<std::uint32_t>()} * 4);
    std::vector<Reader> blocks;
    for (const auto size : sizes) {
        const auto body = r.Text(size);
        if (!r.ok) return {};
        blocks.push_back({std::as_bytes(std::span(body))});
    }
    const auto root = r.Get<std::uint32_t>() ? r.Get<std::uint32_t>() : count;
    if (!r.ok || root >= count) return {};

    struct Object {
        bool shown = false;
        Place local;
    };
    const auto object = [&](Reader& b) {
        Object out;
        const auto index = b.Get<std::uint32_t>();
        std::string name(index < strings.size() ? strings[index] : std::string_view{});
        for (char& c : name) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        b.Text(std::size_t{b.Get<std::uint32_t>()} * 4);
        b.Get<std::uint32_t>();
        out.shown = !(b.Get<std::uint32_t>() & kHidden) && !name.starts_with("editormarker") && !name.starts_with("visibilityeditormarker");
        out.local.origin = b.GetVec();
        // Rows in the file, turning column vectors: its columns are the turned axes.
        const auto x = b.GetVec(), y = b.GetVec(), z = b.GetVec();
        out.local.rotation = {{x.x, y.x, z.x}, {x.y, y.y, z.y}, {x.z, y.z, z.z}};
        out.local.scale = b.Get<float>();
        b.Get<std::uint32_t>();
        return out;
    };

    std::vector<DrawnShape> shapes;
    const auto shape = [&](std::uint32_t index, Reader b, const Place& world) {
        b.Text(4 * sizeof(float));
        const bool skinned = b.Get<std::int32_t>() >= 0;
        const auto shader = b.Get<std::uint32_t>();
        b.Get<std::uint32_t>();
        const auto layout = b.Get<std::uint64_t>();
        const auto triangles = b.Get<std::uint32_t>();
        const auto vertices = b.Get<std::uint16_t>();
        const auto size = b.Get<std::uint32_t>();
        const std::size_t stride = (layout & 0xF) * 4;
        const bool full = layout & 1ULL << 54;
        if (!b.ok || skinned || !size || !triangles || shader >= count || types[shader] != "BSLightingShaderProperty" || stride < (full ? 12U : 6U)) return;
        std::vector<Vec3> points(vertices);
        for (auto& p : points) {
            Reader v{std::as_bytes(std::span(b.Text(stride)))};
            if (!b.ok) return;
            if (full) {
                p = v.GetVec();
            } else {
                p.x = model::Half(v.Get<std::uint16_t>());
                p.y = model::Half(v.Get<std::uint16_t>());
                p.z = model::Half(v.Get<std::uint16_t>());
            }
            p = world.ToWorld(p);
        }
        const auto corners = b.Text(std::size_t{triangles} * 6);
        DrawnShape out{.triangles = {triangles, 0, 0}, .at = world.origin, .scale = world.scale};
        if (types[index] == "BSMeshLODTriShape")
            for (auto& level : out.triangles) level = b.Get<std::uint32_t>();
        if (!b.ok) return;
        for (const auto& p : points) out.bounds.Add(p);
        std::size_t next = 0;
        for (std::size_t level = 0; level < out.triangles.size(); ++level) {
            Aabb reach;
            for (std::size_t left = std::size_t{out.triangles[level]} * 3; left && next + 2 <= corners.size(); --left, next += 2) {
                std::uint16_t corner;
                std::memcpy(&corner, corners.data() + next, sizeof(corner));
                if (corner >= points.size()) return;
                reach.Add(points[corner]);
            }
            if (out.triangles[level]) out.across[level] = (reach.max - reach.min).Length();
        }
        shapes.push_back(out);
    };
    std::vector<bool> seen(count);
    const auto walk = [&](this const auto& self, std::uint32_t index, const Place& world) -> void {
        if (seen[index]) return;
        seen[index] = true;
        auto b = blocks[index];
        object(b);
        const auto children = b.Get<std::uint32_t>();
        for (std::uint32_t i = 0; i < children && b.ok; ++i) {
            const auto child = b.Get<std::uint32_t>();
            if (!b.ok || child >= count) continue;
            const auto type = types[child];
            const bool drawn = type == "BSTriShape" || type == "BSMeshLODTriShape" || type == "BSSubIndexTriShape";
            if (!drawn && !type.contains("Node")) continue;
            auto body = blocks[child];
            const auto fields = object(body);
            if (!fields.shown) continue;
            const auto place = world.Of(fields.local);
            if (drawn) shape(child, body, place);
            else self(child, place);
        }
    };
    walk(root, Place{});
    return shapes;
}
}
