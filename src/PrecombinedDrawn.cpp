#include "fusionframework/FileSize.h"
#include "fusionframework/PrecombinedParts.h"

#include "PrecombinedInternal.h"
#include "PrecombinedTable.h"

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
    std::string file;
    std::size_t ordinal = 0;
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

using table::kRecordBytes, table::kRecordTranslate, table::kRecordScale;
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

struct CachedTable {
    std::vector<table::Shape> entries;
    std::uint64_t used = 0;
};

auto& tables = *new std::unordered_map<std::string, CachedTable>;

std::vector<table::Shape> ReadTable(const std::string& name)
{
    const auto path = "Meshes\\PreCombined\\" + name + ".nif";
    // Too large is known before the file is opened: once open it must be read to its end.
    if (const auto size = files::Size(path.c_str()); !size || *size > 1024 * 1024) return {};
    RE::BSResourceNiBinaryStream stream(path.c_str());
    if (!stream) return {};
    std::string file;
    std::array<char, 16384> chunk;
    while (auto got = stream.DoRead(chunk.data(), chunk.size())) file.append(chunk.data(), got);
    return table::Parse(file);
}

std::span<const table::Shape> FileShapes(std::string_view name)
{
    if (name.size() != 20 || name[8] != '_' || !name.ends_with("_OC")) return {};
    constexpr auto hex = "0123456789abcdefABCDEF";
    if (name.substr(0, 8).find_first_not_of(hex) != name.npos || name.substr(9, 8).find_first_not_of(hex) != name.npos) return {};
    const auto [it, fresh] = tables.try_emplace(std::string(name));
    auto& cached = it->second;
    if (fresh) cached.entries = ReadTable(it->first);
    cached.used = frame;
    return cached.entries;
}

const table::Shape* Lookup(std::string_view name, std::size_t index)
{
    const auto entries = FileShapes(name);
    return index < entries.size() ? &entries[index] : nullptr;
}

struct Candidate {
    RE::NiPointer<RE::BSGeometry> shape;
    RE::BSFixedString file;
    std::size_t ordinal;
};

enum class Route { kSearch, kSingle, kInstance, kNarrow };

struct Selection {
    Route route = Route::kSearch;
    std::vector<const Candidate*> byShape;
};

Selection CompleteMatch(std::span<const Candidate> nearby, const Place& place, const Look& model)
{
    Selection result;
    result.byShape.resize(model.shapes.size());
    std::string_view file, last;
    std::span<const table::Shape> entries;
    for (const auto& candidate : nearby) {
        auto* shape = candidate.shape.get();
        const auto* tri = shape->IsTriShape();
        if (!tri || candidate.file.empty()) continue;
        const auto* inst = shape->IsBSMergeInstancedTriShape();
        if (std::ranges::none_of(model.shapes, [&](const DrawnShape& s) {
            return std::uint64_t{s.triangles[0]} + s.triangles[1] + s.triangles[2] <= tri->numTriangles;
        })) continue;
        if (last != std::string_view(candidate.file)) {
            last = candidate.file;
            entries = FileShapes(last);
        }
        if (candidate.ordinal >= entries.size()) continue;
        const auto* entry = &entries[candidate.ordinal];
        if (entry->parts.empty()) continue;
        if (inst) {
            if (!entry->InstancedLayout(tri->numVertices, tri->numTriangles, inst->trianglesPerSlot)) continue;
        } else if (entry->vertices != tri->numVertices || entry->triangles != tri->numTriangles) continue;
        const auto route = inst ? Route::kInstance : entry->parts.size() == 1 ? Route::kSingle : Route::kNarrow;
        if (route == Route::kSingle && !entry->Matches(ToVec(shape->world.translate), tri->numVertices, tri->numTriangles, place, model.shapes)) continue;
        bool claimed = false;
        for (const auto& part : entry->parts) {
            if (std::ranges::none_of(model.shapes, [&](const DrawnShape& s) { return part.Fits(place, s); })) continue;
            if (claimed || (!file.empty() && file != std::string_view(candidate.file))) return {};
            claimed = true;
            file = candidate.file;
            std::size_t i = 0;
            while (i < result.byShape.size() && (result.byShape[i] || !part.Fits(place, model.shapes[i]))) ++i;
            if (i == result.byShape.size()) return {};
            result.byShape[i] = &candidate;
            if (result.route == Route::kSearch) result.route = route;
            if (result.route != route) result.route = Route::kNarrow;
        }
    }
    if (std::ranges::find(result.byShape, nullptr) != result.byShape.end()) return {};
    return result;
}

using Hints = std::unordered_map<const std::byte*, bool>;

// Run resource lookups on the main thread only for GPU records actually standing at the reference.
Hints InstanceHints(const std::vector<std::shared_ptr<Mesh>>& meshesToSearch, const Place& place, const Look& model)
{
    Hints hints;
    if (!internal::devObjectTables || model.byBounds || model.everyCopy || model.shapes.empty()) return hints;
    for (const auto& mesh : meshesToSearch) {
        if (!mesh->instanced || mesh->file.empty() || mesh->state != Mesh::State::kReady) continue;
        const auto count = mesh->bytes.size() / kRecordBytes;
        for (std::size_t i = 0; i < count; ++i) {
            const auto* record = mesh->bytes.data() + i * kRecordBytes;
            const auto gpu = table::InstancePose(record, mesh->origin);
            if ((gpu.origin - place.origin).Length() > kOnTopOfIt) continue;
            const auto* entry = Lookup(mesh->file, mesh->ordinal);
            if (!entry) break;
            if (auto fits = entry->Instance(gpu, count, model.shapes)) hints.emplace(record, *fits);
        }
    }
    return hints;
}

// Edit is passed by value to installed clients. The backup owns a reference to its destination for exactly the edit's lifetime.
constexpr GUID kDestination{0x1b83648a, 0x4411, 0x47cc, {0xb8, 0x46, 0xcb, 0x85, 0x26, 0x79, 0x30, 0xab}};

std::optional<Edit> Backup(ID3D11DeviceContext* context, RE::BSGeometry& shape)
{
    const auto* data = static_cast<RE::BSGraphics::TriShape*>(shape.rendererData);
    const auto* ib = data ? data->indexBuffer : nullptr;
    if (!ib || !ib->buffer || Uploading(shape)) return {};
    auto* source = reinterpret_cast<ID3D11Buffer*>(ib->buffer);
    const auto bytes = shape.IsTriShape()->numTriangles * 6U;
    D3D11_BUFFER_DESC desc{};
    source->GetDesc(&desc);
    if (!bytes || desc.Usage != D3D11_USAGE_DEFAULT || bytes > ib->dataSize || ib->dataSize - bytes > 2 ||
        std::uint64_t{ib->dataOffset} + bytes > desc.ByteWidth) return {};
    winrt::com_ptr<ID3D11Device> device;
    context->GetDevice(device.put());
    const D3D11_BUFFER_DESC wanted{.ByteWidth = bytes, .Usage = D3D11_USAGE_DEFAULT};
    Edit edit;
    if (FAILED(device->CreateBuffer(&wanted, nullptr, edit.buffer.put())) ||
        FAILED(edit.buffer->SetPrivateDataInterface(kDestination, source))) return {};
    edit.offset = ib->dataOffset;
    edit.hidden.resize(bytes);
    const D3D11_BOX box{edit.offset, 0, 0, edit.offset + bytes, 1, 1};
    context->CopySubresourceRegion(edit.buffer.get(), 0, 0, 0, 0, source, 0, &box);
    return edit;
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

Edit InstanceEdit(const Mesh& mesh, std::size_t record)
{
    // The runtime drops writes that start or end inside a structured buffer element.
    auto edit = EditOf(mesh, record * kRecordBytes, kRecordBytes);
    edit.hidden = edit.original;
    std::memset(edit.hidden.data() + kRecordScale, 0, sizeof(float));
    return edit;
}

// The copies of `mesh` that stand at `place`: those with as many triangles as one of the model's shapes, and the others.
// Found by its bounds, also those of the object's size anywhere inside them (`inBounds`).
void FindRecords(const Mesh& mesh, const Place& place, const Look& model, const Hints& hints, std::vector<Edit>& sized, std::vector<Edit>& others, std::vector<Edit>& inBounds)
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
        if (internal::devObjectTables && table::OtherRotation(mesh.bytes, i, p, scale, place.rotation)) continue;
        // A single wall can have baked plaster and instanced brick. Keep an exact placement alongside the baked parts.
        if (model.byBounds && onIt && table::SamePose(place, table::InstancePose(mesh.bytes.data() + i * kRecordBytes, mesh.origin))) {
            sized.push_back(InstanceEdit(mesh, i));
            continue;
        }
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
        auto edit = InstanceEdit(mesh, i);
        const auto hint = hints.find(mesh.bytes.data() + i * kRecordBytes);
        const bool sizeMatches = hint != hints.end() ? hint->second : slots && mesh.align && std::ranges::any_of(model.shapes, fits);
        (sizeMatches ? sized : onIt || !within ? others : inBounds).push_back(std::move(edit));
    }
}

// Worker thread.
std::vector<Edit> Find(const std::vector<std::shared_ptr<Mesh>>& in, const Place& place, const Look& model, const Hints& hints, bool targeted)
{
    std::vector<Edit> edits, others, inBounds;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto& mesh = in[i];
        if (mesh->state != Mesh::State::kReady) {
            if (targeted) return {};
            continue;
        }
        if (mesh->instanced) {
            const auto first = edits.size();
            FindRecords(*mesh, place, model, hints, edits, others, inBounds);
            if (targeted) {
                const auto& shape = model.shapes[i];
                const auto levels = std::ranges::count_if(shape.triangles, [](auto n) { return n != 0; });
                if (edits.size() - first != static_cast<std::size_t>(levels) || (model.everyCopy && !others.empty())) return {};
                for (const auto& edit : std::span{edits}.subspan(first)) {
                    const auto pose = table::InstancePose(edit.original.data(), mesh->origin);
                    if (!table::Part{shape.triangles, pose, {}}.Fits(place, shape)) return {};
                }
            }
            continue;
        }
        auto shapes = std::span{model.shapes};
        if (targeted) shapes = shapes.subspan(i, 1);
        const auto blocks = model.byBounds ? FindBoxBlocks(mesh->vertices, mesh->indices, place, model.bounds) : FindBlocks(mesh->vertices, mesh->indices, place, shapes);
        if (targeted && !table::CompleteLevels(blocks, shapes.front().triangles)) return {};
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
        auto* target = edit.buffer.get();
        winrt::com_ptr<ID3D11Buffer> destination;
        if (edit.original.empty()) {
            UINT size = sizeof(target);
            if (!target || FAILED(target->GetPrivateData(kDestination, &size, destination.put())) || !destination) continue;
            target = destination.get();
            if (bytes == &Edit::original) {
                context->CopySubresourceRegion(target, 0, edit.offset, 0, 0, edit.buffer.get(), 0, nullptr);
                continue;
            }
        }
        const D3D11_BOX box{edit.offset, 0, 0, edit.offset + static_cast<std::uint32_t>(data.size()), 1, 1};
        context->UpdateSubresource(target, 0, &box, data.data(), 0, 0);
    }
}
}

struct Search::Input {
    explicit Input(Look&& look) : model(std::move(look)) {}
    Look model;
    std::vector<Candidate> nearby;
    Route route = Route::kSearch;
};

namespace {
using Meshes = std::vector<std::shared_ptr<Mesh>>;

bool StageMesh(Meshes& out, ID3D11DeviceContext* context, RE::BSGeometry& shape, std::string_view file, std::size_t index)
{
    auto& mesh = meshes[&shape];
    if (!mesh) mesh = Begin(context, shape);
    if (!mesh) {
        meshes.erase(&shape);
        return false;
    }
    if (mesh->instanced && mesh->file.empty() && !file.empty()) {
        mesh->file = file;
        mesh->ordinal = index;
    }
    mesh->used = frame;
    out.push_back(mesh);
    return true;
}

void StageAll(Meshes& out, ID3D11DeviceContext* context, std::vector<Candidate>& nearby)
{
    out.clear();
    for (const auto& [shape, file, index] : nearby) StageMesh(out, context, *shape, file, index);
    nearby.clear();
}

std::vector<Edit> DirectInstances(const Meshes& in, const Place& place, const Look& model)
{
    std::vector<Edit> edits;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const auto& mesh = *in[i];
        if (mesh.state != Mesh::State::kReady) return {};
        const auto* entry = Lookup(mesh.file, mesh.ordinal);
        if (!entry) return {};
        const auto found = std::ranges::find_if(entry->parts, [&](const auto& p) { return p.Fits(place, model.shapes[i]); });
        if (found == entry->parts.end()) return {};
        const auto records = entry->Records(mesh.bytes, mesh.origin, *found);
        if (records.empty()) return {};
        for (const auto record : records) edits.push_back(InstanceEdit(mesh, record));
    }
    return edits;
}
}

Search::Search(const RE::TESObjectCELL& cell, const Place& place, Look look) : place_(place), input_(std::make_shared<Input>(std::move(look)))
{
    internal::Wake();
    const auto& model = input_->model;
    auto* context = Context();
    if (!context || !cell.loadedData) return;
    const Vec3 centre = place.ToWorld(model.bounds.Centre());
    // Any part of the model: a mesh can hold nothing of it but its highest branches.
    const float reach = (model.bounds.max - model.bounds.min).Length() / 2 * place.scale + 16.0F;
    const bool useTables = internal::devObjectTables && !model.byBounds && !model.shapes.empty();
    std::optional<RendererLock> lock;
    if (!useTables) lock.emplace();
    auto& nearby = input_->nearby;
    RE::BSFixedString name;
    std::size_t ordinal = 0;
    for (const auto& root : cell.loadedData->preCombined) {
        if (!root || root == cell.loadedData->combinedStaticCollision) continue;
        // A named root precedes the anonymous draw nodes, one per NIF shape.
        const bool anonymous = useTables && root->GetName().empty();
        if (useTables && !anonymous) {
            name = root->GetName();
            ordinal = 0;
        }
        ForEachShape(root.get(), [&](RE::BSGeometry& shape) {
            if ((ToVec(shape.worldBound.center) - centre).Length() > shape.worldBound.fRadius + reach) return;
            if (useTables) nearby.push_back({RE::NiPointer<RE::BSGeometry>{&shape}, anonymous ? name : RE::BSFixedString{}, ordinal});
            else StageMesh(meshes_, context, shape, {}, 0);
        });
        if (anonymous) ++ordinal;
    }
    if (!useTables) return;
    const auto match = CompleteMatch(nearby, place, model);
    input_->route = match.route;
    lock.emplace();
    for (const auto* candidate : match.byShape) {
        if (match.route == Route::kSingle) {
            auto edit = Backup(context, *candidate->shape);
            if (!edit) break;
            edits_.push_back(std::move(*edit));
        } else if (!StageMesh(meshes_, context, *candidate->shape, candidate->file, candidate->ordinal)) break;
    }
    if (edits_.size() == model.shapes.size()) {
        nearby.clear();
        done_ = true;
    } else if (meshes_.size() != model.shapes.size()) {
        edits_.clear();
        input_->route = Route::kSearch;
        StageAll(meshes_, context, nearby);
    }
}

bool Search::Done()
{
    if (done_) return true;
    const auto& model = input_->model;
    if (!found_.valid()) {
        const auto waiting = [](const auto& m) { return m->state == Mesh::State::kReading || m->state == Mesh::State::kDecoding; };
        if (std::ranges::any_of(meshes_, waiting)) return false;
        if (input_->route == Route::kInstance) {
            edits_ = DirectInstances(meshes_, place_, model);
            // Two parts can share a pose. Try the original slot matcher on these buffers before reading the neighborhood.
            if (edits_.empty()) input_->route = Route::kNarrow;
        }
        if (input_->route != Route::kInstance) {
            found_ = std::async(std::launch::async, [in = meshes_, place = place_, input = input_, hints = InstanceHints(meshes_, place_, model)] {
                return Find(in, place, input->model, hints, input->route == Route::kNarrow);
            });
        }
    }
    if (found_.valid()) {
        if (found_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
        edits_ = found_.get();
    }
    if (input_->route != Route::kSearch && edits_.size() < model.shapes.size()) {
        if (auto* context = Context()) {
            const RendererLock lock;
            input_->route = Route::kSearch;
            edits_.clear();
            StageAll(meshes_, context, input_->nearby);
            return false;
        }
        edits_.clear();
    }
    input_->nearby.clear();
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
    if (frame % 60 == 0) {
        const auto lifetime = tables.size() > 512 ? 120U : 1200U;
        std::erase_if(tables, [lifetime](const auto& t) { return t.second.used + lifetime < frame; });
    }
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
