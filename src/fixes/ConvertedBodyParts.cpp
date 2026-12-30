#include "fusionframework/Game.h"
#include "fusionframework/icons/Collect.h"

#include "ConvertedBodyParts.h"
#include "ConvertedBodyPartsRules.h"

#include <RE/B/BSGeometrySegmentData.h>
#include <RE/B/BSShaderResourceManager.h>
#include <RE/B/BSSkinInstance.h>
#include <RE/B/BSTriShape.h>
#include <RE/N/NiStream.h>

// VATS finds a body part of a person by segment number: it highlights that segment, and the share of it that is visible
// goes into the hit chance. Clothes converted from New Vegas and Fallout 3 before the converter wrote those segments have
// all of it in one, or cut it by bone count, so parts had no outline and a wrong chance.
namespace fusionfixes::convertedbodyparts {
namespace {
constexpr std::size_t kPostLinkObject = 0x21, kGetSegmentData = 0x3B;
using Linked_t = void (*)(RE::BSTriShape*, RE::NiStream&);
Linked_t original{};

struct Shared {
    std::uint32_t refs;                // 00
    std::uint32_t pad04;               // 04
    RE::BSFixedString file;            // 08
    std::uint32_t parts;               // 10
    std::uint32_t segments;            // 14
    std::uint32_t* first;              // 18
    rules::SegmentInfo* infos;         // 20
};
static_assert(offsetof(Shared, infos) == 0x20);

struct Segments {
    void* vtable;                      // 00
    std::uint64_t refs;                // 08
    Shared* shared;                    // 10
    rules::Segment* segments;          // 18
    void* drawn;                       // 20, a start and a count for each segment
    std::uint32_t drawnCount;          // 28
    std::uint32_t parts;               // 2C
    std::uint32_t count;               // 30
    std::uint32_t triangles;           // 34
    std::uint32_t firstPart;           // 38
    bool dirty;                        // 3C
};
static_assert(offsetof(Segments, parts) == offsetof(RE::BSGeometrySegmentData, segmentCount));
static_assert(offsetof(Segments, dirty) == offsetof(RE::BSGeometrySegmentData, dirty));

template <class T>
void Replace(T*& array, std::span<const T> values)
{
    RE::free(array);
    array = static_cast<T*>(RE::malloc(values.size_bytes()));
    std::ranges::copy(values, array);
}

std::vector<rules::Vertex> Weights(const RE::BSTriShape& shape, const RE::BSGraphics::TriShape& mesh)
{
    using RE::BSGraphics::Vertex;
    auto desc = mesh.vertexDesc;
    const auto stride = desc.GetSize(), at = desc.GetAttributeOffset(Vertex::VA_SKINNING);
    if (!desc.HasFlag(Vertex::VF_SKINNED) || at + 12 > stride || mesh.vertexBuffer->dataSize < std::size_t{ shape.numVertices } * stride) return {};
    std::vector<rules::Vertex> out(shape.numVertices);
    for (std::size_t vertex = 0; vertex < out.size(); ++vertex) {
        const auto* source = static_cast<const std::byte*>(mesh.vertexBuffer->data) + vertex * stride + at;
        std::array<std::uint16_t, 4> weights;
        std::array<std::uint8_t, 4> bones;
        std::memcpy(weights.data(), source, sizeof(weights));
        std::memcpy(bones.data(), source + sizeof(weights), sizeof(bones));
        for (std::size_t slot = 0; slot < 4; ++slot) out[vertex][slot] = { bones[slot], fusionframework::icons::Half(weights[slot]) };
    }
    return out;
}

void Repair(RE::BSTriShape& shape)
{
    const auto vtable = *reinterpret_cast<const std::uintptr_t*>(&shape);
    auto* data = reinterpret_cast<Segments* (**)(RE::BSTriShape*)>(vtable)[kGetSegmentData](&shape);
    const auto* mesh = static_cast<const RE::BSGraphics::TriShape*>(shape.rendererData);
    auto* resources = RE::BSShaderResourceManager::GetSingleton();
    if (!data || !data->segments || !data->parts || !mesh || !mesh->vertexBuffer || !mesh->indexBuffer || !resources || !shape.skinInstance) return;
    if (!mesh->vertexBuffer->data || !mesh->indexBuffer->data || mesh->indexBuffer->dataSize < std::size_t{ shape.numTriangles } * 6) return;

    const std::span indices{ static_cast<const std::uint16_t*>(mesh->indexBuffer->data), std::size_t{ shape.numTriangles } * 3 };
    const auto vertices = Weights(shape, *mesh);
    std::vector<rules::Part> bones;
    for (const auto* bone : shape.skinInstance->bones) bones.push_back(rules::PartOf(bone ? bone->name.c_str() : ""));
    std::vector<std::uint32_t> first(data->parts);
    for (std::uint32_t part = 0; part < data->parts; ++part) first[part] = data->shared ? data->shared->first[part] : part;
    const auto infos = data->shared ? std::span<const rules::SegmentInfo>{ data->shared->infos, data->shared->segments } : std::span<const rules::SegmentInfo>{};
    auto layout = rules::Rebuild(indices, vertices, bones, { data->segments, data->count }, first, infos);
    if (!layout || layout->infos.empty() != !data->shared) return;

    auto* sorted = resources->CreateTriShapeRendererData(mesh->vertexBuffer, mesh->vertexDesc.desc, layout->indices.data(), static_cast<std::uint32_t>(layout->indices.size()));
    if (!sorted) return;
    resources->DecRefTriShape(std::exchange(shape.rendererData, sorted));
    if (auto* shared = data->shared) {
        Replace<std::uint32_t>(shared->first, layout->first);
        Replace<rules::SegmentInfo>(shared->infos, layout->infos);
        shared->parts = static_cast<std::uint32_t>(layout->first.size());
        shared->segments = static_cast<std::uint32_t>(layout->infos.size());
    }
    Replace<rules::Segment>(data->segments, layout->segments);
    data->parts = static_cast<std::uint32_t>(layout->first.size());
    data->count = static_cast<std::uint32_t>(layout->segments.size());
    RE::free(data->drawn);
    data->drawn = RE::calloc(data->count, 8);
    data->dirty = true;
    reinterpret_cast<RE::BSGeometrySegmentData*>(data)->UpdateDrawData();
    static std::once_flag once;
    std::call_once(once, [&] { spdlog::info("converted body parts: '{}' is the first of the clothes whose body parts VATS can find now", shape.name.c_str()); });
}

// Runs on a loading thread, before anybody else has the mesh.
void Linked(RE::BSTriShape* shape, RE::NiStream& stream)
{
    original(shape, stream);
    if (rules::IsConvertedPersonMesh(stream.GetFileName())) Repair(*shape);
}
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::BSSubIndexTriShape[0] };
    // write_vfunc publishes the slot before it returns the original: a model can load on another thread in between.
    original = reinterpret_cast<const Linked_t*>(table.address())[kPostLinkObject];
    table.write_vfunc(kPostLinkObject, &Linked);
}
}
