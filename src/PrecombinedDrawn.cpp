#include "fusionframework/PrecombinedParts.h"

#include "PrecombinedInternal.h"

#include <spdlog/spdlog.h>

#include <thread>
#include <unordered_map>

namespace fusionframework::precombined {

// One of a cell's merged meshes, read back. Records for an instanced one, triangles for a baked one.
struct Mesh {
    enum class State { kReading, kDecoding, kReady, kFailed };

    RE::NiPointer<RE::BSGeometry> shape;
    Vec3 origin;
    std::atomic<State> state = State::kReading;
    std::uint64_t used = 0;

    winrt::com_ptr<ID3D11Buffer> source, staging, vertexStaging;
    std::uint32_t offset = 0;
    std::vector<std::byte> bytes, vertexBytes;

    // Instanced.
    bool instanced = false;
    std::uint32_t align = 0;
    std::vector<std::uint16_t> lookup;

    // Baked.
    std::uint32_t stride = 0;
    bool fullPrecision = false;
    std::vector<Vec3> vertices;
    std::vector<std::uint16_t> indices;
};

namespace {
Vec3 ToVec(const RE::NiPoint3& p) { return {p.x, p.y, p.z}; }

constexpr std::size_t kRecordBytes = 80, kRecordTranslate = 48, kRecordScale = 60;
constexpr float kOnTopOfIt = 1.0F;
// Cells draw with a few dozen merged meshes each; a vehicle meets the same few again and again.
constexpr std::size_t kMostMeshes = 64;

auto& meshes = *new std::unordered_map<const RE::BSGeometry*, std::shared_ptr<Mesh>>;
std::uint64_t frame = 0;

struct RendererLock {
    RendererLock() { RE::BSGraphics::Renderer::GetSingleton()->Lock(); }
    ~RendererLock() { RE::BSGraphics::Renderer::GetSingleton()->Unlock(); }
    RendererLock(const RendererLock&) = delete;
    RendererLock& operator=(const RendererLock&) = delete;
};

ID3D11DeviceContext* Context()
{
    auto* renderer = RE::BSGraphics::GetRendererData();
    return renderer ? reinterpret_cast<ID3D11DeviceContext*>(renderer->context) : nullptr;
}

template <class Fn>
void ForEachShape(RE::NiAVObject* object, Fn&& fn)
{
    if (!object) return;
    if (auto* geometry = object->IsGeometry()) fn(*geometry);
    if (auto* node = object->IsNode())
        for (auto& child : node->children) ForEachShape(child.get(), fn);
}

winrt::com_ptr<ID3D11Buffer> Stage(ID3D11DeviceContext* context, ID3D11Buffer* source, std::uint32_t offset, std::uint32_t bytes)
{
    D3D11_BUFFER_DESC desc{};
    source->GetDesc(&desc);
    winrt::com_ptr<ID3D11Buffer> staging;
    if (!bytes || static_cast<std::uint64_t>(offset) + bytes > desc.ByteWidth) return staging;
    winrt::com_ptr<ID3D11Device> device;
    context->GetDevice(device.put());
    const D3D11_BUFFER_DESC wanted{.ByteWidth = bytes, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ};
    if (FAILED(device->CreateBuffer(&wanted, nullptr, staging.put()))) return staging;
    const D3D11_BOX box{offset, 0, 0, offset + bytes, 1, 1};
    context->CopySubresourceRegion(staging.get(), 0, 0, 0, 0, source, 0, &box);
    return staging;
}

enum class Read { kDone, kPending, kFailed };
Read ReadStaged(ID3D11DeviceContext* context, ID3D11Buffer* staging, std::vector<std::byte>& out)
{
    if (!out.empty()) return Read::kDone;
    D3D11_BUFFER_DESC desc{};
    staging->GetDesc(&desc);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    const HRESULT hr = context->Map(staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped);
    if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return Read::kPending;
    if (FAILED(hr)) return Read::kFailed;
    const auto* data = static_cast<const std::byte*>(mapped.pData);
    out.assign(data, data + desc.ByteWidth);
    context->Unmap(staging, 0);
    return Read::kDone;
}

bool Uploading(const RE::BSGeometry& shape)
{
    const auto* data = static_cast<const RE::BSGraphics::TriShape*>(shape.rendererData);
    return data && ((data->vertexBuffer && data->vertexBuffer->pendingCopy) || (data->indexBuffer && data->indexBuffer->pendingCopy));
}

// Starts reading `shape` back. Null when it has nothing to read.
std::shared_ptr<Mesh> Begin(ID3D11DeviceContext* context, RE::BSGeometry& shape)
{
    auto mesh = std::make_shared<Mesh>();
    mesh->shape.reset(&shape);
    mesh->origin = ToVec(shape.world.translate);
    if (auto* merged = shape.IsBSMergeInstancedTriShape()) {
        if (!merged->shapeDataBuffer || !merged->shapeDataBuffer->buffer) return nullptr;
        mesh->instanced = true;
        mesh->source.copy_from(reinterpret_cast<ID3D11Buffer*>(merged->shapeDataBuffer->buffer));
        D3D11_BUFFER_DESC desc{};
        mesh->source->GetDesc(&desc);
        mesh->staging = Stage(context, mesh->source.get(), 0, desc.ByteWidth);
        mesh->align = merged->trianglesPerSlot;
        if (const auto* table = merged->shapeIdLookupTable; table && table->data && mesh->align) {
            const auto* slots = static_cast<const std::uint16_t*>(table->data);
            mesh->lookup.assign(slots, slots + table->dataSize / sizeof(std::uint16_t));
        }
        return mesh->staging ? mesh : nullptr;
    }
    auto* data = shape.IsTriShape() ? static_cast<RE::BSGraphics::TriShape*>(shape.rendererData) : nullptr;
    if (!data || !data->vertexBuffer || !data->indexBuffer || !data->vertexBuffer->buffer || !data->indexBuffer->buffer) return nullptr;
    mesh->stride = data->vertexDesc.GetSize();
    mesh->fullPrecision = data->vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_FULLPREC);
    if (mesh->stride < (mesh->fullPrecision ? 12U : 8U)) return nullptr;
    mesh->source.copy_from(reinterpret_cast<ID3D11Buffer*>(data->indexBuffer->buffer));
    mesh->offset = data->indexBuffer->dataOffset;
    mesh->staging = Stage(context, mesh->source.get(), mesh->offset, data->indexBuffer->dataSize);
    mesh->vertexStaging = Stage(context, reinterpret_cast<ID3D11Buffer*>(data->vertexBuffer->buffer), data->vertexBuffer->dataOffset, data->vertexBuffer->dataSize);
    return mesh->staging && mesh->vertexStaging ? mesh : nullptr;
}

float HalfToFloat(std::uint16_t h)
{
    const int exponent = h >> 10 & 0x1F;
    const float mantissa = static_cast<float>(h & 0x3FF) / 1024.0F;
    const float value = exponent ? std::ldexp(1.0F + mantissa, exponent - 15) : std::ldexp(mantissa, -14);
    return h & 0x8000 ? -value : value;
}

// Worker thread.
void Decode(Mesh& mesh)
{
    mesh.vertices.resize(mesh.vertexBytes.size() / mesh.stride);
    for (std::size_t i = 0; i < mesh.vertices.size(); ++i) {
        const auto* at = mesh.vertexBytes.data() + i * mesh.stride;
        Vec3 p;
        if (mesh.fullPrecision) {
            std::memcpy(&p, at, sizeof(p));
        } else {
            std::uint16_t h[3];
            std::memcpy(h, at, sizeof(h));
            p = {HalfToFloat(h[0]), HalfToFloat(h[1]), HalfToFloat(h[2])};
        }
        mesh.vertices[i] = p + mesh.origin;
    }
    mesh.indices.resize(mesh.bytes.size() / sizeof(std::uint16_t));
    std::memcpy(mesh.indices.data(), mesh.bytes.data(), mesh.indices.size() * sizeof(std::uint16_t));
    mesh.vertexBytes = {};
    mesh.state = Mesh::State::kReady;
}

Edit EditOf(const Mesh& mesh, std::size_t at, std::size_t bytes)
{
    Edit edit;
    edit.buffer = mesh.source;
    edit.offset = mesh.offset + static_cast<std::uint32_t>(at);
    edit.original.assign(mesh.bytes.begin() + static_cast<std::ptrdiff_t>(at), mesh.bytes.begin() + static_cast<std::ptrdiff_t>(at + bytes));
    return edit;
}

// The copies of `mesh` that stand at `place`: those with as many triangles as one of the model's shapes, and the others.
// Found by its bounds, also those of the object's size anywhere inside them (`inBounds`).
void FindRecords(const Mesh& mesh, const Place& place, const Look& model, std::vector<Edit>& sized, std::vector<Edit>& others, std::vector<Edit>& inBounds)
{
    const std::size_t count = mesh.bytes.size() / kRecordBytes;
    for (std::size_t i = 0; i < count; ++i) {
        Vec3 p;
        float scale = 0;
        std::memcpy(&p, mesh.bytes.data() + i * kRecordBytes + kRecordTranslate, sizeof(p));
        std::memcpy(&scale, mesh.bytes.data() + i * kRecordBytes + kRecordScale, sizeof(scale));
        const auto stands = [&](const DrawnShape& s) {
            return (p + mesh.origin - place.ToWorld(s.at)).Length() <= kOnTopOfIt && std::abs(scale - place.scale * s.scale) <= 0.02F;
        };
        // A collection's are noted by the collection's own spot.
        const bool onIt = (p + mesh.origin - place.origin).Length() <= kOnTopOfIt && std::abs(scale - place.scale) <= 0.02F;
        const bool within = model.byBounds && std::abs(scale - place.scale) <= 0.02F && model.bounds.Holds(place.ToLocal(p + mesh.origin));
        if (!onIt && !within && std::ranges::none_of(model.shapes, stands)) continue;
        const auto slots = static_cast<std::size_t>(std::ranges::count(mesh.lookup, static_cast<std::uint16_t>(i)));
        const auto fits = [&](const DrawnShape& s) {
            std::size_t all = 0, first = 0;
            for (const auto t : s.triangles) {
                const auto n = (t + mesh.align - 1) / mesh.align;
                if (!first) first = n;
                all += n;
            }
            return slots == all || slots == first;
        };
        auto edit = EditOf(mesh, i * kRecordBytes, kRecordBytes);
        // Whole records only: the runtime drops an update that starts or ends inside a structured buffer's element.
        edit.hidden = edit.original;
        std::memset(edit.hidden.data() + kRecordScale, 0, sizeof(float));
        (slots && mesh.align && std::ranges::any_of(model.shapes, fits) ? sized : onIt || !within ? others : inBounds).push_back(std::move(edit));
    }
}

// Worker thread.
std::vector<Edit> Find(const std::vector<std::shared_ptr<Mesh>>& in, const Place& place, const Look& model)
{
    std::vector<Edit> edits, others, inBounds;
    for (const auto& mesh : in) {
        if (mesh->state != Mesh::State::kReady) continue;
        if (mesh->instanced) {
            FindRecords(*mesh, place, model, edits, others, inBounds);
            continue;
        }
        const auto blocks = model.byBounds ? FindBoxBlocks(mesh->vertices, mesh->indices, place, model.bounds) : FindBlocks(mesh->vertices, mesh->indices, place, model.shapes);
        for (const auto& block : blocks) {
            auto edit = EditOf(*mesh, std::size_t{block.firstTriangle} * 6, std::size_t{block.triangles} * 6);
            edit.hidden.resize(edit.original.size());
            edits.push_back(std::move(edit));
        }
    }
    // Two objects can share a spot (a sign and its poster), each in a mesh of its own: the others only when none fits. Nothing
    // shares a tree's, and the game splits its levels into a slot more than their triangles need.
    if (model.everyCopy) edits.insert(edits.end(), std::make_move_iterator(others.begin()), std::make_move_iterator(others.end()));
    if (!edits.empty()) return edits;
    return others.empty() ? inBounds : others;
}

void Write(std::span<const Edit> edits, std::vector<std::byte> Edit::* bytes)
{
    auto* context = Context();
    if (!context || edits.empty()) return;
    const RendererLock lock;
    for (const auto& edit : edits) {
        const auto& data = edit.*bytes;
        const D3D11_BOX box{edit.offset, 0, 0, edit.offset + static_cast<std::uint32_t>(data.size()), 1, 1};
        context->UpdateSubresource(edit.buffer.get(), 0, &box, data.data(), 0, 0);
    }
}
}

Search::Search(const RE::TESObjectCELL& cell, const Place& place, Look look) : place_(place), look_(std::make_shared<const Look>(std::move(look)))
{
    internal::Wake();
    const auto& model = *look_;
    auto* context = Context();
    if (!context || !cell.loadedData) return;
    const Vec3 centre = place.ToWorld(model.bounds.Centre());
    // Any part of the model: a mesh can hold nothing of it but its highest branches.
    const float reach = (model.bounds.max - model.bounds.min).Length() / 2 * place.scale + 16.0F;
    const RendererLock lock;
    for (const auto& root : cell.loadedData->preCombined) {
        if (!root || root == cell.loadedData->combinedStaticCollision) continue;
        ForEachShape(root.get(), [&](RE::BSGeometry& shape) {
            if ((ToVec(shape.worldBound.center) - centre).Length() > shape.worldBound.fRadius + reach) return;
            auto& mesh = meshes[&shape];
            if (!mesh) mesh = Begin(context, shape);
            if (!mesh) {
                meshes.erase(&shape);
                return;
            }
            mesh->used = frame;
            meshes_.push_back(mesh);
        });
    }
}

bool Search::Done()
{
    if (done_) return true;
    if (!found_.valid()) {
        const auto waiting = [](const auto& m) { return m->state == Mesh::State::kReading || m->state == Mesh::State::kDecoding; };
        if (std::ranges::any_of(meshes_, waiting)) return false;
        found_ = std::async(std::launch::async, [in = meshes_, place = place_, look = look_] { return Find(in, place, *look); });
    }
    if (found_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
    edits_ = found_.get();
    meshes_.clear();
    return done_ = true;
}

void Hide(std::span<const Edit> edits) { Write(edits, &Edit::hidden); }
void Show(std::span<const Edit> edits) { Write(edits, &Edit::original); }

bool Ready(const RE::TESObjectCELL& cell)
{
    if (!cell.loadedData || !cell.loadedData->combinedObjectsAttached.load_unchecked()) return false;
    bool ready = true;
    for (const auto& root : cell.loadedData->preCombined) ForEachShape(root.get(), [&](RE::BSGeometry& shape) { ready = ready && !Uploading(shape); });
    return ready;
}

std::vector<const void*> Roots(const RE::TESObjectCELL& cell)
{
    std::vector<const void*> roots;
    if (cell.loadedData)
        for (const auto& root : cell.loadedData->preCombined) roots.push_back(root.get());
    return roots;
}

namespace internal {
void UpdateMeshes()
{
    ++frame;
    auto* context = Context();
    if (!context || meshes.empty()) return;
    const bool reading = std::ranges::any_of(meshes, [](const auto& m) { return m.second->state == Mesh::State::kReading; });
    if (reading) {
        const RendererLock lock;
        for (auto& [_, mesh] : meshes) {
            if (mesh->state != Mesh::State::kReading) continue;
            const auto read = ReadStaged(context, mesh->staging.get(), mesh->bytes);
            const auto readVertices = mesh->instanced ? Read::kDone : ReadStaged(context, mesh->vertexStaging.get(), mesh->vertexBytes);
            if (read == Read::kFailed || readVertices == Read::kFailed) {
                mesh->state = Mesh::State::kFailed;
            } else if (read == Read::kDone && readVertices == Read::kDone) {
                mesh->staging = nullptr;
                mesh->vertexStaging = nullptr;
                if (mesh->instanced) {
                    mesh->state = Mesh::State::kReady;
                } else {
                    mesh->state = Mesh::State::kDecoding;
                    std::thread([mesh] { Decode(*mesh); }).detach();
                }
            }
        }
    }
    if (frame % 60) return;
    std::erase_if(meshes, [](const auto& m) { return m.second->state != Mesh::State::kDecoding && (m.second->shape->refCount <= 1 || m.second->state == Mesh::State::kFailed); });
    while (meshes.size() > kMostMeshes) {
        const auto oldest = std::ranges::min_element(meshes, {}, [](const auto& m) { return m.second->used; });
        if (oldest->second->used + 120 > frame) break;
        meshes.erase(oldest);
    }
}
}
}
