#include "fusionframework/Game.h"

#include "DenseLand.h"
#include "DenseLandCore.h"
#include "F4fsDenseLand.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "../fixes/PatchRuntime.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/LandDrawer.h"
#include "fusionframework/Paths.h"
#include "fusionframework/PluginToml.h"

#include <algorithm>
#include <atomic>
#include <bitset>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <unordered_set>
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

// Whether the game's shader may draw dense land ([DenseLand] bEnabled) and place its grass.
bool g_stock = false;
bool g_stockGrass = false;
bool g_textures = true;

// Set by registerDrawer before any hook, then constant.
std::optional<LandDrawer> g_drawer;
std::atomic<std::shared_ptr<const DrawerSettings>> g_drawerSettings;
std::atomic_bool g_drawerOn{};
std::atomic_bool g_landHooked{};
std::atomic_bool g_grassHooked{};

// Constant once discovered.
bool g_discovered = false;
std::vector<std::unique_ptr<Btd4File>> g_sidecars;
std::unordered_set<const Btd4File*> g_drawable;
// A drawer registers before this DLL's log is open.
std::vector<std::pair<spdlog::level::level_enum, std::string>> g_discoveryLog;

std::mutex g_worldLock;
std::unordered_map<const RE::TESWorldSpace*, const Btd4File*> g_worldSidecar;

using CacheKey = std::tuple<const Btd4File*, std::uint64_t, TextureData>;
struct CacheEntry {
    std::shared_ptr<const CellData> cell;
    std::list<CacheKey>::iterator age;
};
std::mutex g_cacheLock;
std::list<CacheKey> g_cacheAge;
std::map<CacheKey, CacheEntry> g_cache;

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

// What the drawer draws with, or null while the game's shader draws.
std::shared_ptr<const DrawerSettings> Drawing()
{
    return g_drawerOn.load(std::memory_order_relaxed) ? g_drawerSettings.load(std::memory_order_acquire) : nullptr;
}

bool DrawerAccepts(const Btd4File& file, const std::filesystem::path& path)
{
    if (!g_drawer || (!file.UsesExternalMaterials() && !file.HasRawTerrain())) return false;
    const auto bank = file.RawMaterialBank();
    return g_drawer->acceptFile(&file, path.c_str(), file.WorldspaceEditorId().c_str(), bank.empty() ? nullptr : bank.data(), bank.size());
}

void DiscoverSidecars()
{
    if (std::exchange(g_discovered, true)) return;
    const auto note = [](spdlog::level::level_enum level, std::string text) { g_discoveryLog.emplace_back(level, std::move(text)); };
    std::error_code error;
    std::map<std::string, std::size_t> perWorld;
    std::vector<std::unique_ptr<Btd4File>> found;
    for (std::filesystem::directory_iterator it(paths::GameRoot() / L"Data" / L"Terrain", error), end; !error && it != end; it.increment(error)) {
        if (Lower(it->path().extension().string()) != ".btd4") continue;
        std::string reason;
        auto file = Btd4File::Open(it->path(), reason, g_drawer.has_value());
        const bool drawable = file && DrawerAccepts(*file, it->path());
        if (file && file->UsesExternalMaterials() && !drawable) {
            reason = "no material bank";
            file.reset();
        }
        if (!file) {
            note(spdlog::level::warn, std::format("dense land: rejected {} ({})", it->path().filename().string(), reason));
            continue;
        }
        ++perWorld[Lower(file->WorldspaceEditorId())];
        note(spdlog::level::info, std::format("dense land: {} -> worldspace {} ({} cells, plugin {})", it->path().filename().string(),
            file->WorldspaceEditorId(), file->CellCount(), file->PluginNames().front()));
        if (drawable) g_drawable.insert(file.get());
        found.push_back(std::move(file));
    }
    for (auto& file : found) {
        if (perWorld[Lower(file->WorldspaceEditorId())] > 1) {
            note(spdlog::level::err, std::format("dense land: several files claim worldspace {}; all are ignored", file->WorldspaceEditorId()));
            g_drawable.erase(file.get());
        } else {
            g_sidecars.push_back(std::move(file));
        }
    }
}

const Btd4File* SidecarOf(const RE::TESWorldSpace* world)
{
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

// The current worldspace's file, if whoever draws now can use it.
const Btd4File* CurrentSidecar(const DrawerSettings* drawing)
{
    if (!drawing && !g_stock) return nullptr;
    const auto* tes = RE::TES::GetSingleton();
    const auto* file = SidecarOf(tes ? tes->worldSpace : nullptr);
    if (!file) return nullptr;
    return (drawing ? g_drawable.contains(file) : !file->UsesExternalMaterials()) ? file : nullptr;
}

bool DrawerAcceptsCell(const Btd4File& file, const CellData& cell)
{
    const auto bank = file.RawMaterialBank();
    return cell.rawTerrain.empty() || g_drawer->acceptCell(cell.x, cell.y, bank.data(), bank.size(), cell.rawTerrain.data(), cell.rawTerrain.size());
}

std::shared_ptr<const CellData> CachedCell(const Btd4File& file, std::int32_t x, std::int32_t y, const DrawerSettings* drawing)
{
    if (!file.Has(x, y)) return nullptr;
    const CacheKey key{ &file, CellKey(x, y), drawing ? TextureData::kRaw : TextureData::kLayers };
    {
        const std::lock_guard lock(g_cacheLock);
        if (const auto it = g_cache.find(key); it != g_cache.end()) {
            g_cacheAge.splice(g_cacheAge.begin(), g_cacheAge, it->second.age);
            return it->second.cell;
        }
    }
    std::string error;
    auto cell = file.Read(x, y, error, std::get<TextureData>(key));
    if (cell && drawing && !DrawerAcceptsCell(file, *cell)) {
        error = "the renderer refused its textures";
        cell.reset();
    }
    if (!cell) {
        WarnLimited("dense land: cell ({},{}) unreadable ({}); it keeps the game's land", x, y, error);
        return nullptr;
    }
    const std::lock_guard lock(g_cacheLock);
    if (const auto it = g_cache.find(key); it != g_cache.end()) return it->second.cell;
    g_cacheAge.push_front(key);
    g_cache.emplace(key, CacheEntry{ cell, g_cacheAge.begin() });
    while (g_cache.size() > (drawing ? drawing->cellCache : kCellCache)) {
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

std::vector<float> Apron(const Btd4File& file, const CellData& cell, const RE::TESObjectLAND::LoadedLandData& data, const ZOrigin& origin,
    const DrawerSettings* drawing)
{
    const auto west = CachedCell(file, data.cellX - 1, data.cellY, drawing);
    const auto east = CachedCell(file, data.cellX + 1, data.cellY, drawing);
    const auto south = CachedCell(file, data.cellX, data.cellY - 1, drawing);
    const auto north = CachedCell(file, data.cellX, data.cellY + 1, drawing);
    const float deviation = file.UsesExternalMaterials() ? -1.0f : drawing ? drawing->maxDeviation : kMaxCollisionDeviation;
    return BuildHeightApron(file, cell, { west.get(), east.get(), south.get(), north.get() }, data.heights, origin.origin, deviation);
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

// Hands a quadrant to the game's own land shader, in the engine's vertex format and with its material.
void DrawStock(RE::BSTriShape& shape, std::vector<LandVertex>& vertices)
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

void BuildQuadrant(RE::TESObjectLAND::LoadedLandData& data, std::uint32_t quad)
{
    const auto drawing = Drawing();
    const auto* file = CurrentSidecar(drawing.get());
    const auto cell = file ? CachedCell(*file, data.cellX, data.cellY, drawing.get()) : nullptr;
    if (!cell) return;
    auto* shape = data.geom[quad].get();
    const auto* engine = shape ? static_cast<RE::BSGraphics::TriShape*>(shape->rendererData) : nullptr;
    if (!engine || !engine->vertexBuffer || !engine->vertexBuffer->data || shape->numVertices != kCoarseQuadVertexCount ||
        shape->numTriangles != 512 || shape->vertexDesc.desc != kLandVertexDesc ||
        engine->vertexBuffer->dataSize < kCoarseQuadVertexCount * sizeof(LandVertex)) {
        return WarnLimited("dense land: cell ({},{}) quadrant {} is not the game's own land mesh ({} vertices, desc {:#x}); left alone",
            data.cellX, data.cellY, quad, shape ? shape->numVertices : 0, shape ? shape->vertexDesc.desc : 0);
    }
    const auto origin = file->UsesExternalMaterials() ? ZOrigin{ data.baseHeight, 0.0f, 0, true } :
                                                        LandZOrigin(*file, *cell, data.heights, data.baseHeight, kMaxAnchorResidual);
    if (!origin.ok) {
        return WarnLimited("dense land: cell ({},{}) heights disagree with its LAND at {} of 1089 vertices (up to {:.1f} units); it keeps the game's land",
            data.cellX, data.cellY, origin.outliers, origin.residual);
    }
    const auto apron = Apron(*file, *cell, data, origin, drawing.get());
    QuadrantInputs inputs;
    inputs.apron = &apron;
    bool textures = false;
    if (drawing) {
        if (drawing->colors && !cell->colors.empty()) inputs.colors = cell->colors.data();
    } else if (g_textures) {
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
    if (drawing) {
        const auto bank = file->RawMaterialBank();
        const bool external = file->UsesExternalMaterials();
        g_drawer->draw({ &data, quad, file, external, vertices.data(), external ? nullptr : bank.data(), bank.size(),
            external ? nullptr : cell->rawTerrain.data() + quad * kRawPatchBytes, external ? 0 : kRawPatchBytes });
    } else {
        DrawStock(*shape, vertices);
    }
    if (shape->numVertices != vertices.size()) return;
    if (!g_loggedLand.exchange(true)) spdlog::info("dense land: first quadrant drawn by {}, cell ({},{})", drawing ? "Fusion Shaders" : "the game's shader", data.cellX, data.cellY);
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
    std::shared_ptr<const std::vector<std::uint16_t>> external;
    std::shared_ptr<const DrawerSettings> drawing;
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
    std::shared_ptr<const std::vector<std::uint16_t>> external;  // the drawer's instances, for a file without a bank
};

// Empty when the quadrant keeps the ground textures' grass.
std::optional<std::vector<QuadrantGrass>> QuadrantGrassTypes(const Btd4File& file, const CellData& cell, int quadrant)
{
    std::vector<QuadrantGrass> types;
    if (file.UsesExternalMaterials()) {
        const auto sink = [](void* context, const RE::TESGrass* grass, const std::uint16_t* instances, std::uint32_t count) {
            static_cast<std::vector<QuadrantGrass>*>(context)->push_back({ 0, grass,
                std::make_shared<const std::vector<std::uint16_t>>(instances, instances + static_cast<std::size_t>(count) * kGrassInstanceHalfs) });
        };
        if (!g_drawer->grass(&file, cell.x, cell.y, quadrant, sink, &types)) return std::nullopt;
        return types;
    }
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
    std::optional<std::vector<QuadrantGrass>> types;
    std::size_t served = 0;
    std::bitset<kCoarseQuadVertexCount> seen;
};
thread_local PointCursor t_cursor;

// A Fusion Shaders that registers no drawer can be switched to its own dense land while the game runs.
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
    const auto drawing = Drawing();
    if (!(drawing ? drawing->grass : g_stockGrass)) return g_getGrassParameters(land, quadrant, vertex, out, capacity);
    const auto* file = data && out && capacity && quadrant >= 0 && quadrant < 4 && vertex >= 0 &&
                               vertex < static_cast<std::int32_t>(kCoarseQuadVertexCount) && (g_drawer || !ForeignLand(*data)) ?
                           CurrentSidecar(drawing.get()) :
                           nullptr;
    const auto cell = file ? CachedCell(*file, data->cellX, data->cellY, drawing.get()) : nullptr;
    if (!cell) return g_getGrassParameters(land, quadrant, vertex, out, capacity);

    auto& cursor = t_cursor;
    if (cursor.land != land || cursor.quadrant != quadrant || cursor.cell != cell || cursor.seen.test(static_cast<std::size_t>(vertex)))
        cursor = { land, quadrant, cell, QuadrantGrassTypes(*file, *cell, quadrant) };
    cursor.seen.set(static_cast<std::size_t>(vertex));
    if (!cursor.types) return g_getGrassParameters(land, quadrant, vertex, out, capacity);
    const auto count = std::min({ cursor.types->size() - cursor.served, static_cast<std::size_t>(capacity), kMaxGrassTypes });
    for (std::size_t i = 0; i < count; ++i) {
        const auto& type = (*cursor.types)[cursor.served + i];
        out[i] = MakeAreaParameter(*type.grass);
        t_bindings[i] = { &out[i].grassParam, cell, file, type.index, quadrant, type.external, drawing };
    }
    cursor.served += count;
    t_bindingCount = count;
    return static_cast<std::int32_t>(count);
}

// The ground that is drawn: the dense heights, or LAND's where the cell kept them.
const std::vector<float>& GrassApron(const Btd4File& file, const std::shared_ptr<const CellData>& cell, const RE::TESObjectLAND::LoadedLandData& data,
    const DrawerSettings* drawing)
{
    struct Cache {
        std::shared_ptr<const CellData> cell;
        const RE::TESObjectLAND::LoadedLandData* data = nullptr;
        float baseHeight = 0.0f;
        float deviation = 0.0f;
        std::vector<float> apron;
    };
    thread_local Cache cache;
    const float deviation = drawing ? drawing->maxDeviation : kMaxCollisionDeviation;
    if (cache.cell == cell && cache.data == &data && cache.baseHeight == data.baseHeight && cache.deviation == deviation) return cache.apron;
    const auto origin = LandZOrigin(file, *cell, data.heights, data.baseHeight, kMaxAnchorResidual);
    cache = { cell, &data, data.baseHeight, deviation,
        origin.ok ? Apron(file, *cell, data, origin, drawing) : BuildHeightApron(file, *cell, {}, data.heights, 0.0f, 0.0f) };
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

    constexpr std::uint32_t kBatch = 1024;
    const auto add = [&](const std::vector<std::uint16_t>& from, std::uint32_t count) {
        for (std::uint32_t offset = 0; offset < count; offset += kBatch)
            addInstances(shape, std::min(kBatch, count - offset), from.data() + static_cast<std::size_t>(offset) * kGrassInstanceHalfs);
    };
    if (binding.external) {
        const auto count = static_cast<std::uint32_t>(binding.external->size() / kGrassInstanceHalfs);
        if (count > InstanceRoom(current, halfs)) return WarnLimited("dense land: a grass batch in cell ({},{}) does not fit its shape", params.cellX, params.cellY);
        return add(*binding.external, count);
    }

    GrassPlacementFrame frame;
    frame.cellX = params.cellX;
    frame.cellY = params.cellY;
    frame.apron = &GrassApron(*binding.file, binding.cell, *data, binding.drawing.get());
    frame.baseHeight = data->baseHeight;
    frame.waterHeight = params.cellWaterHeight;
    if (binding.drawing) frame.density = binding.drawing->grassDensity;
    thread_local std::vector<std::uint16_t> instances;
    instances.clear();
    const auto& grass = binding.cell->grassPoints;
    for (const auto& run : grass.runs)
        if (run.grass == binding.grass && run.Quadrant() == binding.quadrant)
            PlaceGrassRun(grass.grasses[run.grass], run, std::span(grass.points).subspan(run.firstPoint, run.pointCount), frame, instances);
    const auto total = static_cast<std::uint32_t>(instances.size() / kGrassInstanceHalfs);
    const auto room = std::min(total, InstanceRoom(current, halfs));
    add(instances, room);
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

bool RegisterDrawer(const LandDrawer& drawer)
{
    // Too late once the files are sorted out; a second renderer never gets land.
    if (g_discovered) return false;
    g_drawer = drawer;
    DiscoverSidecars();
    return !g_drawable.empty();
}

void Configure(const DrawerSettings& settings)
{
    g_drawerSettings.store(std::make_shared<const DrawerSettings>(settings), std::memory_order_release);
    g_drawerOn.store(g_drawer && settings.land, std::memory_order_release);
}

const void* FileOf(const RE::TESWorldSpace* world)
{
    const auto* file = g_landHooked.load(std::memory_order_acquire) ? SidecarOf(world) : nullptr;
    return file && g_drawable.contains(file) ? file : nullptr;
}

bool HasCell(const void* file, std::int32_t x, std::int32_t y) { return static_cast<const Btd4File*>(file)->Has(x, y); }
bool GrassHooked() { return g_grassHooked.load(std::memory_order_acquire); }

constexpr LandDrawerAPI kDrawerApi{ &RegisterDrawer, &Configure, &FileOf, &HasCell, &GrassHooked };
}

const LandDrawerAPI* DrawerApi() { return &kDrawerApi; }

void Install()
{
    const auto toml = FrameworkToml().LoadShared();
    const bool enabled = toml->GetBool("DenseLand", "bEnabled", true);
    if (!enabled && !g_drawer) return;
    const bool verified = fusionfixes::VerifiedRuntime("dense land").has_value();
    if (!verified && !g_drawer) return;
    if (!g_drawer && F4fsOwnsLand()) {
        spdlog::info("dense land: Fusion Shaders draws it; nothing hooked");
        return;
    }
    DiscoverSidecars();
    for (const auto& [level, text] : g_discoveryLog) spdlog::log(level, "{}", text);
    g_stock = enabled && verified;
    if (g_stock ? g_sidecars.empty() : g_drawable.empty()) {
        spdlog::info("dense land: no usable Data/Terrain/*.btd4; nothing hooked");
        return;
    }
    g_textures = toml->GetBool("DenseLand", "bTextures", true);
    const bool stockGrass = g_stock && toml->GetBool("DenseLand", "bGrass", true);
    if (!hooks::Install({ RE::ID::TESObjectLAND::CreateGeometry, &CreateGeometry, reinterpret_cast<void**>(&g_createGeometry) }, "dense land")) return;
    g_landHooked = true;
    spdlog::info("dense land: land hooked (textures {}{})", g_textures ? "on" : "off", g_drawer ? ", Fusion Shaders draws when its dense terrain is on" : "");
    if (!stockGrass && g_drawable.empty()) return;
    const std::array grass{
        hooks::Hook{ ids::DenseLand::CreateGrass, &CreateGrass, reinterpret_cast<void**>(&g_createGrass) },
        hooks::Hook{ ids::DenseLand::GetGrassParameters, &GetGrassParameters, reinterpret_cast<void**>(&g_getGrassParameters) },
    };
    if (!hooks::Install(grass, "dense land grass")) return;
    g_stockGrass = stockGrass;
    g_grassHooked = true;
    spdlog::info("dense land: grass hooked");
}
}

extern "C" __declspec(dllexport) const fusionframework::denseland::LandDrawerAPI* FusionFramework_GetLandDrawerAPI(std::uint32_t version)
{
    return version == fusionframework::denseland::kLandDrawerVersion ? fusionframework::denseland::DrawerApi() : nullptr;
}
