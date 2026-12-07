#include "fusionframework/Game.h"

#include "DenseLand.h"
#include "DenseLandCore.h"
#include "F4fsDenseLand.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "../fixes/PatchRuntime.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Paths.h"
#include "fusionframework/PluginToml.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <utility>

namespace fusionframework::denseland {
namespace {
constexpr std::uint64_t kLandVertexDesc = 0x000BB00605430208;
constexpr std::size_t kMaxGrassTypes = 16;
constexpr float kMaxAnchorResidual = 256.0f;
// How far the drawn ground may stray from LAND's, which collision, foot IK and navmesh still follow. Stays under
// kSkirtDepth, so a cell beside one that kept LAND shows no gap.
constexpr float kMaxCollisionDeviation = 16.0f;
constexpr std::size_t kCellCache = 128;

bool g_textures = true;
std::vector<std::unique_ptr<Btd4File>> g_sidecars;

std::mutex g_worldLock;
std::unordered_map<const RE::TESWorldSpace*, const Btd4File*> g_worldSidecar;

struct CacheEntry {
    std::shared_ptr<const CellData> cell;
    std::list<std::pair<const Btd4File*, std::uint64_t>>::iterator age;
};
std::mutex g_cacheLock;
std::list<std::pair<const Btd4File*, std::uint64_t>> g_cacheAge;
std::map<std::pair<const Btd4File*, std::uint64_t>, CacheEntry> g_cache;

std::mutex g_indexLock;
RE::BSGraphics::IndexBuffer* g_indexBuffer = nullptr;

std::atomic<unsigned> g_warnings{};
std::atomic_bool g_loggedLand{};
std::atomic_bool g_loggedTextures{};
std::atomic_bool g_loggedGrass{};

using CreateGeometry_t = void (*)(RE::TESObjectLAND::LoadedLandData*, std::uint32_t);
using CreateTriShape_t = RE::BSGraphics::TriShape* (*)(RE::BSGraphics::Renderer*, std::uint32_t&, void*, std::uint64_t, RE::BSGraphics::IndexBuffer*);
using CreateIndexBuffer_t = RE::BSGraphics::IndexBuffer* (*)(RE::BSGraphics::Renderer*, std::uint32_t, const std::uint16_t*);
using GetGrassParameters_t = std::int32_t (*)(const RE::TESObjectLAND*, std::int32_t, std::int32_t, RE::TESGrassAreaParam*, std::uint32_t);
using CreateGrass_t = std::uint32_t (*)(void*, const RE::CreateGrassParams&);
// The key is {u32 grassID, i16 groupX, i16 groupY}; the name is assigned into the string.
using LoadGrassType_t = void* (*)(void*, const RE::GrassParam*, std::int32_t, std::int32_t, std::uint64_t*, RE::BSFixedString*);
using AddInstances_t = void (*)(void*, std::uint32_t, const std::uint16_t*);

CreateGeometry_t g_createGeometry = nullptr;
GetGrassParameters_t g_getGrassParameters = nullptr;
CreateGrass_t g_createGrass = nullptr;

template <class... Args>
void WarnLimited(spdlog::format_string_t<Args...> format, Args&&... args)
{
    if (g_warnings.fetch_add(1) < 40) spdlog::warn(format, std::forward<Args>(args)...);
}

std::string Lower(std::string text)
{
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

void DiscoverSidecars()
{
    std::error_code error;
    std::map<std::string, std::size_t> perWorld;
    std::vector<std::unique_ptr<Btd4File>> found;
    for (std::filesystem::directory_iterator it(paths::GameRoot() / L"Data" / L"Terrain", error), end; !error && it != end; it.increment(error)) {
        if (Lower(it->path().extension().string()) != ".btd4") continue;
        std::string reason;
        auto file = Btd4File::Open(it->path(), reason);
        if (!file) {
            spdlog::warn("dense land: rejected {} ({})", it->path().filename().string(), reason);
            continue;
        }
        ++perWorld[Lower(file->WorldspaceEditorId())];
        spdlog::info("dense land: {} -> worldspace {} ({} cells, plugin {})", it->path().filename().string(), file->WorldspaceEditorId(),
            file->CellCount(), file->PluginNames().front());
        found.push_back(std::move(file));
    }
    for (auto& file : found) {
        if (perWorld[Lower(file->WorldspaceEditorId())] > 1)
            spdlog::error("dense land: several files claim worldspace {}; all are ignored", file->WorldspaceEditorId());
        else
            g_sidecars.push_back(std::move(file));
    }
}

const Btd4File* CurrentSidecar()
{
    const auto* tes = RE::TES::GetSingleton();
    const auto* world = tes ? tes->worldSpace : nullptr;
    if (!world) return nullptr;
    const std::lock_guard lock(g_worldLock);
    if (const auto it = g_worldSidecar.find(world); it != g_worldSidecar.end()) return it->second;
    const auto* file = world->GetFile(0);
    const std::string_view plugin = file ? file->GetFilename() : std::string_view{};
    const std::string_view editorId = world->editorID.c_str() ? std::string_view{ world->editorID.c_str() } : std::string_view{};
    const auto match = std::ranges::find_if(g_sidecars, [&](const auto& sidecar) { return SidecarMatchesWorldspace(*sidecar, editorId, plugin); });
    const auto* sidecar = match != g_sidecars.end() ? match->get() : nullptr;
    g_worldSidecar.emplace(world, sidecar);
    spdlog::info("dense land: worldspace {} ({}) {}", editorId, plugin, sidecar ? "uses its file" : "has no file");
    return sidecar;
}

std::shared_ptr<const CellData> CachedCell(const Btd4File& file, std::int32_t x, std::int32_t y)
{
    if (!file.Has(x, y)) return nullptr;
    const auto key = std::make_pair(&file, CellKey(x, y));
    {
        const std::lock_guard lock(g_cacheLock);
        if (const auto it = g_cache.find(key); it != g_cache.end()) {
            g_cacheAge.splice(g_cacheAge.begin(), g_cacheAge, it->second.age);
            return it->second.cell;
        }
    }
    std::string error;
    auto cell = file.Read(x, y, error);
    if (!cell) {
        WarnLimited("dense land: cell ({},{}) unreadable ({}); it keeps the game's land", x, y, error);
        return nullptr;
    }
    const std::lock_guard lock(g_cacheLock);
    if (const auto it = g_cache.find(key); it != g_cache.end()) return it->second.cell;
    g_cacheAge.push_front(key);
    g_cache.emplace(key, CacheEntry{ cell, g_cacheAge.begin() });
    while (g_cache.size() > kCellCache) {
        g_cache.erase(g_cacheAge.back());
        g_cacheAge.pop_back();
    }
    return cell;
}

RE::TESForm* Resolve(const Btd4File& file, const FormRef& ref)
{
    if (ref.Empty() || ref.plugin >= file.PluginNames().size()) return nullptr;
    return forms::LookupForm(ref.objectId, file.PluginNames()[ref.plugin]);
}

std::vector<float> Apron(const Btd4File& file, const CellData& cell, const RE::TESObjectLAND::LoadedLandData& data, const ZOrigin& origin)
{
    const auto west = CachedCell(file, data.cellX - 1, data.cellY);
    const auto east = CachedCell(file, data.cellX + 1, data.cellY);
    const auto south = CachedCell(file, data.cellX, data.cellY - 1);
    const auto north = CachedCell(file, data.cellX, data.cellY + 1);
    return BuildHeightApron(file, cell, { west.get(), east.get(), south.get(), north.get() }, data.heights, origin.origin, kMaxCollisionDeviation);
}

RE::BSGraphics::Renderer* Renderer()
{
    auto* data = RE::BSGraphics::GetRendererData();
    return data ? reinterpret_cast<RE::BSGraphics::Renderer*>(reinterpret_cast<std::byte*>(data) - offsetof(RE::BSGraphics::Renderer, data)) : nullptr;
}

RE::BSGraphics::IndexBuffer* DenseIndexBuffer(RE::BSGraphics::Renderer* renderer)
{
    const std::lock_guard lock(g_indexLock);
    if (!g_indexBuffer) {
        const auto indices = BuildQuadrantIndices();
        static REL::Relocation<CreateIndexBuffer_t> create{ ids::DenseLand::CreateIndexBuffer };
        g_indexBuffer = create(renderer, static_cast<std::uint32_t>(indices.size()), indices.data());
    }
    return g_indexBuffer;
}

std::optional<LayerSlots> QuadrantLayers(const Btd4File& file, const CellData& cell, const RE::TESObjectLAND::LoadedLandData& data, std::uint32_t quad)
{
    const auto* base = data.defQuadTexture[quad];
    std::array<const void*, 12> overlays{};
    for (std::size_t i = 0; i < overlays.size(); ++i) {
        const auto* land = data.quadTextureArray[quad][i];
        // The engine gives a landscape texture without a texture set a weight but nothing to draw.
        if (land && !land->textureSet) return std::nullopt;
        overlays[i] = land ? land->textureSet : nullptr;
    }
    std::array<const void*, kLayersPerQuad> layers{};
    for (std::size_t i = 0; i < layers.size(); ++i) {
        const auto* form = Resolve(file, cell.layers[quad * kLayersPerQuad + i]);
        const auto* land = form ? form->As<RE::TESLandTexture>() : nullptr;
        layers[i] = land ? land->textureSet : nullptr;
    }
    return MatchLayers(base ? base->textureSet : nullptr, overlays, layers);
}

// The only code that knows who draws dense land: here the stock shader, from the engine's own vertex format and material.
// A renderer with its own land shader would take the quadrant over at this point.
void DrawQuadrant(RE::BSTriShape& shape, std::vector<LandVertex>& vertices)
{
    auto* renderer = Renderer();
    auto* resources = RE::BSShaderResourceManager::GetSingleton();
    auto* indexBuffer = renderer ? DenseIndexBuffer(renderer) : nullptr;
    if (!resources || !indexBuffer) return WarnLimited("dense land: the renderer is not ready");
    auto size = static_cast<std::uint32_t>(vertices.size() * sizeof(LandVertex));
    static REL::Relocation<CreateTriShape_t> create{ RE::ID::BSGraphics::Renderer::CreateTriShape };
    auto* dense = create(renderer, size, vertices.data(), kLandVertexDesc, indexBuffer);
    if (!dense) return WarnLimited("dense land: the renderer refused a quadrant");
    const auto bounds = ComputeBounds(vertices);
    resources->DecRefTriShape(std::exchange(shape.rendererData, dense));
    shape.numTriangles = static_cast<std::uint32_t>(kQuadTriangleCount);
    shape.numVertices = static_cast<std::uint16_t>(vertices.size());
    shape.modelBound.center = { bounds.center[0], bounds.center[1], bounds.center[2] };
    shape.modelBound.fRadius = bounds.radius;
}

void BuildQuadrant(const RE::TESObjectLAND::LoadedLandData& data, std::uint32_t quad)
{
    const auto* file = CurrentSidecar();
    const auto cell = file ? CachedCell(*file, data.cellX, data.cellY) : nullptr;
    if (!cell) return;
    auto* shape = data.geom[quad].get();
    const auto* engine = shape ? static_cast<RE::BSGraphics::TriShape*>(shape->rendererData) : nullptr;
    if (!engine || !engine->vertexBuffer || !engine->vertexBuffer->data || shape->numVertices != kCoarseQuadVertexCount ||
        shape->numTriangles != 512 || shape->vertexDesc.desc != kLandVertexDesc ||
        engine->vertexBuffer->dataSize < kCoarseQuadVertexCount * sizeof(LandVertex)) {
        return WarnLimited("dense land: cell ({},{}) quadrant {} is not the game's own land mesh ({} vertices, desc {:#x}); left alone",
            data.cellX, data.cellY, quad, shape ? shape->numVertices : 0, shape ? shape->vertexDesc.desc : 0);
    }
    const auto origin = LandZOrigin(*file, *cell, data.heights, data.baseHeight, kMaxAnchorResidual);
    if (!origin.ok) {
        return WarnLimited("dense land: cell ({},{}) heights disagree with its LAND at {} of 1089 vertices (up to {:.1f} units); it keeps the game's land",
            data.cellX, data.cellY, origin.outliers, origin.residual);
    }
    const auto apron = Apron(*file, *cell, data, origin);
    QuadrantInputs inputs;
    inputs.apron = &apron;
    bool textures = false;
    if (g_textures) {
        if (!cell->colors.empty()) inputs.colors = cell->colors.data();
        if (!cell->alphas.empty()) {
            if (const auto slots = QuadrantLayers(*file, *cell, data, quad)) {
                inputs.alphas = cell->alphas.data();
                inputs.slots = *slots;
                textures = true;
            } else {
                WarnLimited("dense land: cell ({},{}) quadrant {} draws textures the file does not list; it keeps LAND's blend", data.cellX, data.cellY, quad);
            }
        }
    }
    std::array<LandVertex, kCoarseQuadVertexCount> coarse{};
    std::memcpy(coarse.data(), engine->vertexBuffer->data, sizeof(coarse));
    auto vertices = BuildQuadrantVertices(static_cast<int>(quad), coarse, inputs);
    DrawQuadrant(*shape, vertices);
    if (shape->numVertices != vertices.size()) return;
    if (!g_loggedLand.exchange(true)) spdlog::info("dense land: first quadrant drawn, cell ({},{})", data.cellX, data.cellY);
    if (textures && !g_loggedTextures.exchange(true)) spdlog::info("dense land: first dense texture blend, cell ({},{})", data.cellX, data.cellY);
}

void CreateGeometry(RE::TESObjectLAND::LoadedLandData* data, std::uint32_t quad)
{
    if (data && quad < 4) {
        // A quadrant shape outlives its buffers: the engine refills it for the next cell without resetting the counts a
        // dense build left, and would draw 9216 triangles over 289 vertices.
        if (auto* shape = data->geom[quad].get(); shape && shape->numVertices == kQuadVertexCount) {
            shape->numVertices = static_cast<std::uint16_t>(kCoarseQuadVertexCount);
            shape->numTriangles = 512;
        }
    }
    g_createGeometry(data, quad);
    if (!data || quad >= 4) return;
    try {
        BuildQuadrant(*data, quad);
    } catch (const std::exception& error) {
        WarnLimited("dense land: cell ({},{}) quadrant {} failed ({}); it keeps the game's land", data->cellX, data->cellY, quad, error.what());
    }
}

// The grass index of the cell's points that this parameter places in `quadrant`.
struct Binding {
    const RE::GrassParam* parameter = nullptr;
    std::shared_ptr<const CellData> cell;
    const Btd4File* file = nullptr;
    std::uint8_t grass = 0;
    int quadrant = 0;
};
thread_local std::array<Binding, kMaxGrassTypes> t_bindings;
thread_local std::size_t t_bindingCount = 0;

RE::TESGrassAreaParam MakeAreaParameter(const RE::TESGrass& grass)
{
    // Field for field what the engine's GetGrassParameters writes after zeroing the entry.
    const auto* waveOffset = RE::GetINISetting("fWaveOffsetRange:Grass");
    RE::TESGrassAreaParam parameter{};
    parameter.grassParam.geomFilename = grass.GetModel();
    parameter.grassParam.grassID = grass.GetFormID();
    parameter.grassParam.positionRange = grass.GetPositionRange();
    parameter.grassParam.heightRange = grass.GetHeightRange();
    parameter.grassParam.colorRange = grass.GetColorRange();
    parameter.grassParam.waveOffsetRange = waveOffset ? waveOffset->GetFloat() : 1.75f;
    parameter.grassParam.wavePeriod = grass.GetWavePeriod();
    parameter.grassParam.vertexLighting = grass.GetVertexLighting();
    parameter.grassParam.uniformScaling = grass.GetUniformScaling();
    parameter.grassParam.fitToSlope = grass.GetFitToSlope();
    std::ranges::fill(parameter.density, static_cast<float>(static_cast<std::uint8_t>(grass.GetDensity())) * 0.01f);
    return parameter;
}

struct QuadrantGrass {
    std::uint8_t index = 0;
    const RE::TESGrass* grass = nullptr;
};

std::vector<QuadrantGrass> QuadrantGrassTypes(const Btd4File& file, const CellData& cell, int quadrant)
{
    std::vector<QuadrantGrass> types;
    std::array<bool, 256> listed{};
    for (const auto& run : cell.grassPoints.runs) {
        if (run.Quadrant() != quadrant || std::exchange(listed[run.grass], true)) continue;
        const auto& ref = cell.grassPoints.grasses[run.grass].form;
        const auto* form = Resolve(file, ref);
        if (const auto* grass = form ? form->As<RE::TESGrass>() : nullptr)
            types.push_back({ run.grass, grass });
        else
            WarnLimited("dense land: grass {:06X} of {} does not exist; cell ({},{}) goes without it", ref.objectId, file.PluginNames()[ref.plugin], cell.x, cell.y);
    }
    return types;
}

// The engine visits each grass vertex of a quadrant once, on one thread, so a vertex seen again (or another land or
// quadrant) starts a new pass.
struct PointCursor {
    const RE::TESObjectLAND* land = nullptr;
    std::int32_t quadrant = -1;
    std::shared_ptr<const CellData> cell;
    std::vector<QuadrantGrass> types;
    std::size_t served = 0;
    std::bitset<kCoarseQuadVertexCount> seen;
};
thread_local PointCursor t_cursor;

// Fusion Shaders can be switched to its own dense land while the game runs.
bool ForeignLand(const RE::TESObjectLAND::LoadedLandData& data)
{
    return std::ranges::any_of(data.geom, [](const auto& shape) { return shape && shape->vertexDesc.desc != kLandVertexDesc; });
}

// The file's points are the cell's whole grass: each quadrant's grass list is served once here, CreateGrass adds every
// point of a grass straight to the group shape and returns 0, so the engine adds nothing of its own.
std::int32_t GetGrassParameters(const RE::TESObjectLAND* land, std::int32_t quadrant, std::int32_t vertex, RE::TESGrassAreaParam* out, std::uint32_t capacity)
{
    t_bindingCount = 0;
    const auto* data = land ? land->loadedData : nullptr;
    const auto* file = data && out && capacity && quadrant >= 0 && quadrant < 4 && vertex >= 0 &&
                               vertex < static_cast<std::int32_t>(kCoarseQuadVertexCount) && !ForeignLand(*data) ?
                           CurrentSidecar() :
                           nullptr;
    const auto cell = file ? CachedCell(*file, data->cellX, data->cellY) : nullptr;
    if (!cell) return g_getGrassParameters(land, quadrant, vertex, out, capacity);

    auto& cursor = t_cursor;
    if (cursor.land != land || cursor.quadrant != quadrant || cursor.cell != cell || cursor.seen.test(static_cast<std::size_t>(vertex)))
        cursor = { land, quadrant, cell, QuadrantGrassTypes(*file, *cell, quadrant) };
    cursor.seen.set(static_cast<std::size_t>(vertex));
    const auto count = std::min({ cursor.types.size() - cursor.served, static_cast<std::size_t>(capacity), kMaxGrassTypes });
    for (std::size_t i = 0; i < count; ++i) {
        const auto& type = cursor.types[cursor.served + i];
        out[i] = MakeAreaParameter(*type.grass);
        t_bindings[i] = { &out[i].grassParam, cell, file, type.index, quadrant };
    }
    cursor.served += count;
    t_bindingCount = count;
    return static_cast<std::int32_t>(count);
}

// The ground that is drawn: the dense heights, or LAND's where the cell kept them.
const std::vector<float>& GrassApron(const Btd4File& file, const std::shared_ptr<const CellData>& cell, const RE::TESObjectLAND::LoadedLandData& data)
{
    struct Cache {
        std::shared_ptr<const CellData> cell;
        const RE::TESObjectLAND::LoadedLandData* data = nullptr;
        float baseHeight = 0.0f;
        std::vector<float> apron;
    };
    thread_local Cache cache;
    if (cache.cell == cell && cache.data == &data && cache.baseHeight == data.baseHeight) return cache.apron;
    const auto origin = LandZOrigin(file, *cell, data.heights, data.baseHeight, kMaxAnchorResidual);
    cache = { cell, &data, data.baseHeight,
        origin.ok ? Apron(file, *cell, data, origin) : BuildHeightApron(file, *cell, {}, data.heights, 0.0f, 0.0f) };
    return cache.apron;
}

void PlaceGrass(void* manager, const RE::CreateGrassParams& params, const Binding& binding)
{
    const auto* data = params.land ? params.land->loadedData : nullptr;
    if (!data) return;
    static REL::Relocation<LoadGrassType_t> loadGrassType{ ids::DenseLand::LoadGrassType };
    static REL::Relocation<AddInstances_t> addInstances{ ids::DenseLand::AddInstances };
    std::uint64_t key = 0;
    RE::BSFixedString name;
    auto* shape = static_cast<std::byte*>(loadGrassType(manager, params.grassParam, params.cellX / 12, params.cellY / 12, &key, &name));
    if (!shape) return;
    // BSMultiStreamInstanceTriShape: instance buffer, count and halfs per instance, the same on OG and AE.
    const auto* buffer = *reinterpret_cast<std::uint16_t* const*>(shape + 0x198);
    const auto current = *reinterpret_cast<const std::uint32_t*>(shape + 0x1A0);
    const auto halfs = *reinterpret_cast<const std::uint32_t*>(shape + kHalfsPerInstanceOffset);
    if (!buffer || halfs != kGrassInstanceHalfs) return WarnLimited("dense land: a grass shape in cell ({},{}) takes no instances", params.cellX, params.cellY);

    GrassPlacementFrame frame;
    frame.cellX = params.cellX;
    frame.cellY = params.cellY;
    frame.apron = &GrassApron(*binding.file, binding.cell, *data);
    frame.baseHeight = data->baseHeight;
    frame.waterHeight = params.cellWaterHeight;
    thread_local std::vector<std::uint16_t> instances;
    instances.clear();
    const auto& grass = binding.cell->grassPoints;
    for (const auto& run : grass.runs)
        if (run.grass == binding.grass && run.Quadrant() == binding.quadrant)
            PlaceGrassRun(grass.grasses[run.grass], run, std::span(grass.points).subspan(run.firstPoint, run.pointCount), frame, instances);
    constexpr std::uint32_t kBatch = 1024;
    const auto total = static_cast<std::uint32_t>(instances.size() / kGrassInstanceHalfs);
    const auto room = std::min(total, InstanceRoom(current, halfs));
    for (std::uint32_t offset = 0; offset < room; offset += kBatch)
        addInstances(shape, std::min(kBatch, room - offset), instances.data() + static_cast<std::size_t>(offset) * kGrassInstanceHalfs);
    if (room < total) WarnLimited("dense land: cell ({},{}) drops {} of {} points of one grass; its shape is full", params.cellX, params.cellY, total - room, total);
    if (room && !g_loggedGrass.exchange(true)) spdlog::info("dense land: first grass placed, cell ({},{}), {} points", params.cellX, params.cellY, room);
}

std::uint32_t CreateGrass(void* manager, const RE::CreateGrassParams& params)
{
    for (std::size_t i = 0; i < t_bindingCount; ++i)
        if (t_bindings[i].parameter == params.grassParam) {
            PlaceGrass(manager, params, t_bindings[i]);
            return 0;
        }
    return g_createGrass(manager, params);
}

bool F4fsOwnsLand()
{
    if (!GetModuleHandleW(L"F4FS.dll")) return false;
    const auto toml = config::ReadFile(config::PluginTomlPath("F4FS"));
    return F4fsDrawsDenseLand(toml ? std::optional<std::string_view>{ *toml } : std::nullopt);
}
}

void Install()
{
    const auto toml = FrameworkToml().LoadShared();
    if (!toml->GetBool("DenseLand", "bEnabled", true)) return;
    if (!fusionfixes::VerifiedRuntime("dense land")) return;
    if (F4fsOwnsLand()) {
        spdlog::info("dense land: Fusion Shaders draws it; nothing hooked");
        return;
    }
    DiscoverSidecars();
    if (g_sidecars.empty()) {
        spdlog::info("dense land: no usable Data/Terrain/*.btd4; nothing hooked");
        return;
    }
    g_textures = toml->GetBool("DenseLand", "bTextures", true);
    if (!hooks::Install({ RE::ID::TESObjectLAND::CreateGeometry, &CreateGeometry, reinterpret_cast<void**>(&g_createGeometry) }, "dense land")) return;
    spdlog::info("dense land: land hooked (textures {})", g_textures ? "on" : "off");
    if (!toml->GetBool("DenseLand", "bGrass", true)) return;
    const std::array grass{
        hooks::Hook{ ids::DenseLand::CreateGrass, &CreateGrass, reinterpret_cast<void**>(&g_createGrass) },
        hooks::Hook{ ids::DenseLand::GetGrassParameters, &GetGrassParameters, reinterpret_cast<void**>(&g_getGrassParameters) },
    };
    if (hooks::Install(grass, "dense land grass")) spdlog::info("dense land: grass hooked");
}
}
