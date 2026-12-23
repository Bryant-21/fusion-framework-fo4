#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "LightLOD.h"
#include "Scan.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"

#include <DirectXMath.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <thread>

namespace fusionframework::lightlod {
namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

// The lamps' GPU buffer, a fixed 10 MB: every installed world and conversion together holds under 30,000 lamps.
constexpr std::uint32_t kPoolChunks = 4096;
constexpr std::uint32_t kNoSlot = ~0u;
constexpr int kUploadsPerFrame = 256;
constexpr std::size_t kLiveChecksPerFrame = 512;

// RendererData's own slots, filled in creation order.
constexpr std::size_t kMainTemp = 4, kMainDepth = 2;

struct Constants {
    DirectX::XMFLOAT4X4 invViewProj, viewProj;
    float camera[4], origin[4], full[4], fade[4], look[4], rates[4];
    GridMask grid;
};
static_assert(sizeof(Constants) == 272);

struct GpuChunk {
    float centre[3];
    std::uint32_t first, count, handsOver, unused[2];
};
static_assert(sizeof(GpuChunk) == 32);

// What the game may hold of a lamp, as runtime FormIDs; 0 = none.
struct Live {
    std::uint32_t ref, parent, water, waterParent;
    bool parentOpposite, waterParentOpposite, startsOff;
};

struct Slot {
    std::uint32_t index = kNoSlot;
    bool stale = false;  // a lamp in it switched on or off since the upload
};

struct Batch {
    std::vector<GpuLamp> lamps;
    std::vector<Live> live;  // one a lamp; none for a tile's
    std::vector<Chunk> chunks;
    std::vector<Slot> slots;  // one a chunk
    double origin[3]{};       // from the current worldspace's
    bool shown = false;
    bool handsOver = false;
    std::size_t cursor = 0;
};

struct Tile {
    double x, y;
    Batch batch;
};

// A world of the scene with the ones that use its LOD.
struct Group {
    std::uint32_t root;
    float west, south, east, north;
    bool operator==(const Group&) const = default;
};

struct Shaders {
    ComPtr<ID3DBlob> update, vertex, pixel;
};

struct Job {
    std::atomic<bool> done{false};
    std::stop_source stop;
    Load load;
    std::vector<std::uint32_t> worldIds;       // of load.worlds
    std::vector<std::size_t> groupOf;          // of load.worlds
    std::vector<std::uint32_t> pluginFormIds;  // of load.plugins: the first FormID of each
    std::vector<Group> groups;
    std::vector<Batch> batches;  // of groups
    bool (*wantsLamp)(const Candidate&, bool){};
    bool compile = false;
    Shaders shaders;
};

struct Placed {
    Group group;
    double origin[3];
    bool placesTiles;
};

std::mutex mutex;
Settings settings;
std::vector<Placed> scene;
float sceneDistance = 0;
std::optional<Renderer> renderer;
bool hooked = false;
bool failed = false;
std::vector<WorldInfo> worldInfo;
std::vector<std::pair<Group, Batch>> worlds;  // every group read so far
std::map<std::uint64_t, Tile> tiles;
std::shared_ptr<Job> job;
Shaders shaders;
bool inScene = false;  // the current worldspace is on the scene's map
std::size_t checked = 0;  // the batch whose lamps' live state is read next
Clock::time_point lastFrame{};

struct Gpu {
    ComPtr<ID3D11ComputeShader> update;
    ComPtr<ID3D11VertexShader> vertex;
    ComPtr<ID3D11PixelShader> pixel;
    ComPtr<ID3D11Buffer> constants, lamps, shown, chunks;
    ComPtr<ID3D11ShaderResourceView> lampsView, shownView, chunksView;
    ComPtr<ID3D11UnorderedAccessView> shownWrite;
    ComPtr<ID3D11BlendState> add;
    ComPtr<ID3D11RasterizerState> rasterizer;
    ComPtr<ID3D11DepthStencilState> depthOff;
    std::vector<std::uint32_t> freeSlots;
};
Gpu gpu;

template <class F>
void EachBatch(F&& visit)
{
    for (auto& [group, batch] : worlds) visit(batch);
    for (auto& [key, tile] : tiles) visit(tile.batch);
}

void FreeSlots(Batch& batch)
{
    for (auto& slot : batch.slots)
        if (slot.index != kNoSlot) gpu.freeSlots.push_back(std::exchange(slot, {}).index);
}

void ReleaseGpu()
{
    EachBatch(FreeSlots);
    gpu = {};
}

// A scan still running keeps its place until it ends: the renderer's wantsLamp never runs twice at once.
void Release()
{
    if (job) job->stop.request_stop();
    if (job && job->done.load(std::memory_order_acquire)) job.reset();
    for (auto& [key, tile] : tiles) FreeSlots(tile.batch);
    worlds.clear();
    gpu = {};
}

// Sorts lamps (and what is known about each) into chunks.
void Arrange(Batch& batch)
{
    std::vector<std::uint32_t> order(batch.lamps.size());
    std::iota(order.begin(), order.end(), 0u);
    std::ranges::sort(order, {}, [&](std::uint32_t i) { return CurveKey(batch.lamps[i].pos[0], batch.lamps[i].pos[1]); });
    const auto sorted = [&](auto& values) {
        if (values.empty()) return;
        std::remove_reference_t<decltype(values)> out;
        out.reserve(values.size());
        for (const auto i : order) out.push_back(values[i]);
        values = std::move(out);
    };
    sorted(batch.lamps);
    sorted(batch.live);
    batch.chunks = CutChunks(batch.lamps);
    batch.slots.assign(batch.chunks.size(), {});
}

ComPtr<ID3DBlob> Compile(const std::string& source, const char* entry, const char* target)
{
    ComPtr<ID3DBlob> code, errors;
    if (FAILED(::D3DCompile(source.data(), source.size(), "LightLOD", nullptr, nullptr, entry, target,
                            D3DCOMPILE_ENABLE_STRICTNESS | D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
        spdlog::error("light lod: {}: {}", entry, errors ? static_cast<const char*>(errors->GetBufferPointer()) : "compile failed");
        return nullptr;
    }
    return code;
}

bool LiveOn(const Live& live, const LiveInput& lamp, const LiveInput& water)
{
    return LiveOn(lamp) && !(live.water && LiveOn(water));
}

void Work(Job& work)
{
    if (work.compile) {
        // bin2c ends each file with a NUL.
        const auto text = [](const unsigned char* bytes, std::size_t size) { return std::string(reinterpret_cast<const char*>(bytes), size - 1); };
        static constexpr unsigned char core[]{
#include "Core.hlsl.h"
        };
        static constexpr unsigned char sprites[]{
#include "Sprites.hlsl.h"
        };
        const auto source = text(core, sizeof(core)) + text(sprites, sizeof(sprites));
        work.shaders = {Compile(source, "UpdateCS", "cs_5_0"), Compile(source, "SpriteVS", "vs_5_0"), Compile(source, "SpritePS", "ps_5_0")};
    }
    const auto start = Clock::now();
    const auto result = ScanPlacedLights(work.load, work.stop.get_token());
    if (work.stop.stop_requested()) return;
    work.batches.resize(work.groups.size());
    const auto formId = [&](const FormKey& key) { return key ? work.pluginFormIds[key.plugin] + key.id : 0; };
    std::vector<std::string> names;
    for (const auto& path : work.load.plugins) {
        names.push_back(path.filename().string());
        std::ranges::transform(names.back(), names.back().begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    }
    for (const auto& placed : result.lights) {
        const auto& group = work.groups[work.groupOf[placed.world]];
        const auto [x, y, z] = placed.pos;
        if (x < group.west || x >= group.east || y < group.south || y >= group.north) continue;
        const auto& base = work.load.lights.at(placed.base);
        if (base.flags & kOffByDefault) continue;
        bool wanted = IsLamp(base.flags);
        if (work.wantsLamp)
            wanted = work.wantsLamp({names[placed.ref.plugin].c_str(), placed.ref.id, base.formId, work.worldIds[placed.world], placed.pos}, wanted);
        if (!wanted) continue;
        auto& batch = work.batches[work.groupOf[placed.world]];
        const Live live{formId(placed.ref), formId(placed.parent), formId(placed.water), formId(placed.waterParent),
                        placed.parentOpposite, placed.waterParentOpposite, placed.startsOff};
        auto& lamp = batch.lamps.emplace_back(MakeLamp(placed.pos, placed.radius > 0 ? placed.radius : base.radius, base.color, base.fade));
        lamp.on = LiveOn(live, {.startsOff = live.startsOff}, {});
        batch.live.push_back(live);
    }
    std::string counts;
    for (std::size_t i = 0; i < work.groups.size(); ++i) {
        Arrange(work.batches[i]);
        if (const auto lamps = work.batches[i].lamps.size())
            counts += std::format("{}{:08X} {}", counts.empty() ? "" : ", ", work.groups[i].root, lamps);
    }
    spdlog::info("light lod: {} ms for {} references; lamps: {}; {} under water left out, {} under water that can drain{}{}",
                 std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count(), result.references, counts,
                 result.underwater, result.drainable, result.error.empty() ? "" : "; ", result.error);
}

// Everything the scan needs of the game's forms, read here on the game's own thread.
void StartScan(std::vector<Group> groups)
{
    auto* handler = RE::TESDataHandler::GetSingleton();
    if (!handler) return;
    auto next = std::make_shared<Job>();
    std::unordered_map<const RE::TESFile*, std::uint32_t> plugins;
    const auto addPlugin = [&](const RE::TESFile* file) {
        if (!file || !file->IsActive()) return;
        plugins.emplace(file, static_cast<std::uint32_t>(next->load.plugins.size()));
        next->load.plugins.push_back(std::filesystem::path(file->path) / file->GetFilename());
        next->pluginFormIds.push_back((static_cast<std::uint32_t>(file->GetCompileIndex()) << 24) + (static_cast<std::uint32_t>(file->GetSmallFileCompileIndex()) << 12));
    };
    // `files` keeps the load order with light plugins in place; the two compiled lists do not.
    for (const auto* file : handler->files)
        if (file != handler->activeFile) addPlugin(file);
    addPlugin(handler->activeFile);
    const auto keyOf = [&](RE::TESForm& form) {
        const auto found = plugins.find(form.GetFile(0));
        return found == plugins.end() ? FormKey{} : FormKey{found->second, form.GetLocalFormID()};
    };
    for (std::size_t i = 0; i < groups.size(); ++i) {
        for (const auto id : RelatedWorlds(groups[i].root, worldInfo)) {
            auto* world = RE::TESForm::GetFormByID<RE::TESWorldSpace>(id);
            if (!world) continue;
            // TESWorldSpace::GetDefaultWaterHeight: the first world up the kLand parents.
            const auto* water = world;
            while (const auto* parent = water->GetParentWorld(RE::TESWorldSpace::PARENT_USE_FLAG::kLand)) water = parent;
            next->load.worlds.push_back({keyOf(*world), water->defaultWaterHeight});
            next->worldIds.push_back(id);
            next->groupOf.push_back(i);
        }
    }
    for (auto* light : handler->GetFormArray<RE::TESObjectLIGH>())
        if (const auto key = light ? keyOf(*light) : FormKey{})
            next->load.lights.emplace(key, LightBase{light->GetFormID(), light->data.color, light->data.flags.underlying(),
                                                     static_cast<float>(light->data.radius), light->fade});
    for (auto* activator : handler->GetFormArray<RE::TESObjectACTI>()) {
        const auto key = activator && activator->waterForm ? keyOf(*activator) : FormKey{};
        if (!key) continue;
        const auto& [min, max] = std::tie(activator->boundData.boundMin, activator->boundData.boundMax);
        next->load.waters.emplace(key, WaterBounds{{float(min.x), float(min.y), float(min.z)}, {float(max.x), float(max.y), float(max.z)}});
    }
    next->groups = std::move(groups);
    next->compile = !shaders.pixel;
    if (renderer) {
        if (renderer->beforeScan) renderer->beforeScan();
        next->wantsLamp = renderer->wantsLamp;
    }
    job = next;
    std::thread([next] {
        try {
            Work(*next);
        } catch (const std::exception& e) {
            spdlog::error("light lod: {}", e.what());
        }
        next->done.store(true, std::memory_order_release);
    }).detach();
}

void ReadWorldInfo()
{
    if (!worldInfo.empty()) return;
    if (auto* handler = RE::TESDataHandler::GetSingleton())
        for (const auto* world : handler->GetFormArray<RE::TESWorldSpace>()) {
            if (!world) continue;
            const auto* parent = world->GetParentWorld(RE::TESWorldSpace::PARENT_USE_FLAG::kLOD);
            worldInfo.push_back({world->GetFormID(), parent ? parent->GetFormID() : 0});
        }
}

// Takes a finished scan, starts one for the groups that still lack theirs, and places what shows from the worldspace whose LOD
// is `root`'s.
void UpdateWorlds(std::uint32_t root)
{
    if (job && job->done.load(std::memory_order_acquire)) {
        const auto finished = std::exchange(job, nullptr);
        if (finished->stop.stop_requested()) finished->groups.clear();
        for (std::size_t i = 0; i < finished->groups.size(); ++i)
            worlds.emplace_back(finished->groups[i], i < finished->batches.size() ? std::move(finished->batches[i]) : Batch{});
        if (finished->compile) shaders = finished->shaders;
        failed = !finished->stop.stop_requested() && (!shaders.update || !shaders.vertex || !shaders.pixel);
    }
    constexpr World whole{};
    const std::array own{Placed{{root, whole.west, whole.south, whole.east, whole.north}, {}, false}};
    const auto on = std::ranges::find(scene, root, [](const Placed& p) { return p.group.root; });
    inScene = on != scene.end();
    const Placed here = inScene ? *on : own.front();
    const auto wanted = inScene ? std::span<const Placed>(scene) : std::span<const Placed>(own);
    if (!job) {
        std::vector<Group> missing;
        for (const auto& placed : wanted)
            if (!std::ranges::contains(worlds, placed.group, &std::pair<Group, Batch>::first)) missing.push_back(placed.group);
        if (!missing.empty()) StartScan(std::move(missing));
    }
    for (auto& [group, batch] : worlds) {
        const auto placed = std::ranges::find(wanted, group, &Placed::group);
        batch.shown = placed != wanted.end();
        for (int i = 0; batch.shown && i < 3; ++i) batch.origin[i] = placed->origin[i] - here.origin[i];
        batch.handsOver = group.root == root;
        if (!batch.shown) FreeSlots(batch);
    }
    for (auto& [key, tile] : tiles) {
        auto& batch = tile.batch;
        batch.shown = inScene;
        batch.handsOver = here.placesTiles;
        batch.origin[0] = tile.x - here.origin[0];
        batch.origin[1] = tile.y - here.origin[1];
        batch.origin[2] = -here.origin[2];
        if (!batch.shown) FreeSlots(batch);
    }
}

LiveInput ReadLive(std::uint32_t ref, std::uint32_t parent, bool opposite, bool startsOff)
{
    LiveInput in{.startsOff = startsOff, .parentOpposite = opposite};
    if (auto* form = ref ? RE::TESForm::GetFormByID(ref) : nullptr) {
        in.refLoaded = true;
        in.refDisabled = form->IsDisabled() || form->IsDeleted();
    }
    if (auto* form = parent ? RE::TESForm::GetFormByID(parent) : nullptr) {
        in.parentLoaded = true;
        in.parentDisabled = form->IsDisabled();
    }
    return in;
}

// Some lamps a frame, all of them within a second or two. One the game no longer holds keeps its last state: a lamp scrapped
// at a settlement stays out once its cell unloads.
void RefreshLiveState()
{
    std::size_t left = kLiveChecksPerFrame;
    for (std::size_t visited = 0; left && visited <= worlds.size(); ++visited) {
        if (checked >= worlds.size()) checked = 0;
        if (worlds.empty()) return;
        auto& batch = worlds[checked].second;
        for (; batch.shown && left && batch.cursor < batch.live.size(); ++batch.cursor, --left) {
            const auto& live = batch.live[batch.cursor];
            const auto lamp = ReadLive(live.ref, live.parent, live.parentOpposite, live.startsOff);
            const auto water = ReadLive(live.water, live.waterParent, live.waterParentOpposite, false);
            if (!lamp.refLoaded && !lamp.parentLoaded && !water.refLoaded && !water.parentLoaded) continue;
            const std::uint32_t on = LiveOn(live, lamp, water);
            if (std::exchange(batch.lamps[batch.cursor].on, on) != on) batch.slots[batch.cursor / kChunkLamps].stale = true;
        }
        if (batch.shown && batch.cursor < batch.live.size()) return;
        batch.cursor = 0;
        ++checked;
    }
}

// The climate's own day, an hour's ramp after each switch. No lamps indoors or without a climate.
float Night(const RE::Sky& sky)
{
    const auto* climate = sky.currentClimate;
    if (!climate || sky.mode.get() == RE::Sky::Mode::kInterior) return 0;
    static const auto* transition = RE::GameSettingCollection::GetSingleton()->GetSetting("fSunAlphaTransTime");
    // Sun::Update: from the middle of the sunrise to the middle of the sunset, widened by half the sun's fade. Ten-minute counts.
    const float half = transition ? transition->GetFloat() / 2 : 0;
    return NightAmount(sky.currentGameHour, (climate->sunriseBegin + climate->sunriseEnd) / 12.0F - half,
                       (climate->sunsetBegin + climate->sunsetEnd) / 12.0F + half);
}

const RE::BSGraphics::CameraStateData& WorldCamera(RE::BSGraphics::State& state)
{
    // Both jitter variants of the world camera sit in the cache; the one matching TAA is this frame's.
    static const REL::Relocation<RE::NiCamera**> camera{ids::LightLOD::WorldCamera};
    static const REL::Relocation<bool*> taa{ids::LightLOD::EnableTAA};
    const RE::BSGraphics::CameraStateData* found = nullptr;
    for (const auto& entry : state.cameraDataCache)
        if (entry.referenceCamera == *camera && (!found || entry.useJitter == *taa)) found = &entry;
    return found ? *found : state.cameraState;
}

// GridCellArray holds dimension x dimension cells, null where none is loaded. One still in the attach queue is not drawn yet.
GridMask AttachedCells(const RE::GridCellArray& grid)
{
    static std::vector<CellCoord> attached;
    attached.clear();
    for (std::size_t i = 0; grid.gridCell && i < std::size_t{grid.dimension} * grid.dimension; ++i) {
        const auto* cell = grid.gridCell[i].cell;
        const auto* at = cell && cell->IsAttached() ? cell->GetCoordinates() : nullptr;
        if (at && std::ranges::none_of(grid.queuedAttach, [&](const auto& queued) { return queued.cell == cell; }))
            attached.push_back({at->cellX, at->cellY});
    }
    return BuildGridMask(grid.centerX, grid.centerY, grid.dimension, attached);
}

bool CreateGpu(ID3D11Device* device)
{
    if (gpu.pixel) return true;
    const auto structured = [&](ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view, UINT count, UINT stride, bool written, bool dynamic) {
        D3D11_BUFFER_DESC desc{.ByteWidth = count * stride, .Usage = dynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_DEFAULT,
            .BindFlags = D3D11_BIND_SHADER_RESOURCE | (written ? UINT(D3D11_BIND_UNORDERED_ACCESS) : 0),
            .CPUAccessFlags = dynamic ? UINT(D3D11_CPU_ACCESS_WRITE) : 0, .MiscFlags = D3D11_RESOURCE_MISC_BUFFER_STRUCTURED, .StructureByteStride = stride};
        return SUCCEEDED(device->CreateBuffer(&desc, nullptr, &buffer)) && SUCCEEDED(device->CreateShaderResourceView(buffer.Get(), nullptr, &view));
    };
    D3D11_BUFFER_DESC constants{.ByteWidth = sizeof(Constants), .BindFlags = D3D11_BIND_CONSTANT_BUFFER};
    // Colour only: the scene's alpha stays.
    D3D11_BLEND_DESC blend{};
    blend.RenderTarget[0] = {TRUE, D3D11_BLEND_ONE, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD, D3D11_BLEND_ZERO, D3D11_BLEND_ONE, D3D11_BLEND_OP_ADD,
        D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE};
    D3D11_RASTERIZER_DESC raster{.FillMode = D3D11_FILL_SOLID, .CullMode = D3D11_CULL_NONE};
    D3D11_DEPTH_STENCIL_DESC depth{.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO, .DepthFunc = D3D11_COMPARISON_ALWAYS};
    const auto code = [](const ComPtr<ID3DBlob>& blob) { return std::pair(blob->GetBufferPointer(), blob->GetBufferSize()); };
    const auto [update, updateSize] = code(shaders.update);
    const auto [vertex, vertexSize] = code(shaders.vertex);
    const auto [pixel, pixelSize] = code(shaders.pixel);
    if (!structured(gpu.lamps, gpu.lampsView, kPoolChunks * kChunkLamps, sizeof(GpuLamp), false, false) ||
        !structured(gpu.shown, gpu.shownView, kPoolChunks * kChunkLamps, 2 * sizeof(float), true, false) ||
        !structured(gpu.chunks, gpu.chunksView, kPoolChunks, sizeof(GpuChunk), false, true) ||
        FAILED(device->CreateUnorderedAccessView(gpu.shown.Get(), nullptr, &gpu.shownWrite)) ||
        FAILED(device->CreateBuffer(&constants, nullptr, &gpu.constants)) || FAILED(device->CreateBlendState(&blend, &gpu.add)) ||
        FAILED(device->CreateRasterizerState(&raster, &gpu.rasterizer)) || FAILED(device->CreateDepthStencilState(&depth, &gpu.depthOff)) ||
        FAILED(device->CreateComputeShader(update, updateSize, nullptr, &gpu.update)) ||
        FAILED(device->CreateVertexShader(vertex, vertexSize, nullptr, &gpu.vertex)) ||
        FAILED(device->CreatePixelShader(pixel, pixelSize, nullptr, &gpu.pixel))) {
        gpu = {};
        return false;
    }
    gpu.freeSlots.resize(kPoolChunks);
    std::iota(gpu.freeSlots.rbegin(), gpu.freeSlots.rend(), 0u);
    return true;
}

void Upload(ID3D11DeviceContext* context, const Batch& batch, std::size_t index)
{
    const auto& chunk = batch.chunks[index];
    const UINT first = batch.slots[index].index * kChunkLamps;
    const D3D11_BOX box{first * UINT(sizeof(GpuLamp)), 0, 0, (first + chunk.count) * UINT(sizeof(GpuLamp)), 1, 1};
    context->UpdateSubresource(gpu.lamps.Get(), 0, &box, batch.lamps.data() + chunk.first, 0, 0);
}

struct View {
    float camera[3];  // render-relative
    float origin[3];
    float focal;  // px
    DirectX::XMFLOAT4X4 viewProj;
    float distance;
};

// The chunks in range as the shader reads them, those in view first. Uploads the ones that enter it.
std::uint32_t CollectChunks(ID3D11DeviceContext* context, const View& view, std::vector<GpuChunk>& out)
{
    static std::vector<GpuChunk> behind;
    out.clear();
    behind.clear();
    int uploads = kUploadsPerFrame;
    using namespace DirectX;
    const auto columns = XMMatrixTranspose(XMLoadFloat4x4(&view.viewProj));
    const std::array sides{XMPlaneNormalize(columns.r[3] + columns.r[0]), XMPlaneNormalize(columns.r[3] - columns.r[0]),
                           XMPlaneNormalize(columns.r[3] + columns.r[1]), XMPlaneNormalize(columns.r[3] - columns.r[1])};
    EachBatch([&](Batch& batch) {
        if (!batch.shown) return;
        for (std::size_t i = 0; i < batch.chunks.size(); ++i) {
            const auto& chunk = batch.chunks[i];
            auto& slot = batch.slots[i];
            GpuChunk item{.count = chunk.count, .handsOver = batch.handsOver};
            for (int k = 0; k < 3; ++k) item.centre[k] = static_cast<float>(batch.origin[k] + chunk.centre[k] - view.origin[k]);
            const float distance = std::hypot(item.centre[0] - view.camera[0], item.centre[1] - view.camera[1], item.centre[2] - view.camera[2]);
            if (distance - chunk.radius > view.distance) {
                if (slot.index != kNoSlot) gpu.freeSlots.push_back(std::exchange(slot, {}).index);
                continue;
            }
            if (slot.index == kNoSlot) {
                if (!uploads || gpu.freeSlots.empty()) {
                    if (static bool reported = false; uploads && !std::exchange(reported, true))
                        spdlog::warn("light lod: more than {} lamps in range; the rest stay dark", kPoolChunks * kChunkLamps);
                    continue;
                }
                --uploads;
                slot = {gpu.freeSlots.back()};
                gpu.freeSlots.pop_back();
                Upload(context, batch, i);
                // Below 0: never set, so a lamp takes its first target at once (LL_Follow).
                static const auto unset = [] {
                    std::array<float, 2 * kChunkLamps> values;
                    values.fill(-1);
                    return values;
                }();
                const UINT first = slot.index * UINT(sizeof(unset));
                const D3D11_BOX box{first, 0, 0, first + UINT(sizeof(unset)), 1, 1};
                context->UpdateSubresource(gpu.shown.Get(), 0, &box, unset.data(), 0, 0);
            } else if (std::exchange(slot.stale, false)) {
                Upload(context, batch, i);
            }
            item.first = slot.index * kChunkLamps;
            const auto centre = XMVectorSet(item.centre[0], item.centre[1], item.centre[2], 1);
            // A sprite reaches past its lamp, at most this share of the distance.
            const float reach = chunk.radius + distance * LL_kExtentSigmas * LL_kMaxHaloSigmaPx / view.focal;
            const bool visible = std::ranges::all_of(sides, [&](const XMVECTOR& side) { return XMVectorGetX(XMPlaneDotCoord(side, centre)) > -reach; });
            (visible ? out : behind).push_back(item);
        }
    });
    const auto visible = static_cast<std::uint32_t>(out.size());
    out.insert(out.end(), behind.begin(), behind.end());
    return visible;
}

// The state the pass changes, put back exactly.
class SavedState {
public:
    explicit SavedState(ID3D11DeviceContext* context) : context_(context)
    {
        context->IAGetInputLayout(&layout_);
        context->IAGetPrimitiveTopology(&topology_);
        context->VSGetShader(&vertex_, nullptr, nullptr);
        context->HSGetShader(&hull_, nullptr, nullptr);
        context->DSGetShader(&domain_, nullptr, nullptr);
        context->GSGetShader(&geometry_, nullptr, nullptr);
        context->PSGetShader(&pixel_, nullptr, nullptr);
        context->CSGetShader(&compute_, nullptr, nullptr);
        context->VSGetConstantBuffers(0, 1, &vertexConstants_);
        context->PSGetConstantBuffers(0, 1, &pixelConstants_);
        context->CSGetConstantBuffers(0, 1, &computeConstants_);
        context->VSGetShaderResources(0, kViews, vertexViews_);
        context->PSGetShaderResources(0, kViews, pixelViews_);
        context->CSGetShaderResources(0, kViews, computeViews_);
        context->CSGetUnorderedAccessViews(0, 1, &computeWrite_);
        context->RSGetState(&rasterizer_);
        context->RSGetViewports(&viewportCount_, viewports_);
        context->OMGetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets_, &depth_);
        context->OMGetBlendState(&blend_, blendFactor_, &sampleMask_);
        context->OMGetDepthStencilState(&depthState_, &stencilRef_);
    }
    SavedState(const SavedState&) = delete;
    SavedState& operator=(const SavedState&) = delete;
    ~SavedState()
    {
        context_->IASetInputLayout(layout_.Get());
        context_->IASetPrimitiveTopology(topology_);
        context_->VSSetShader(vertex_.Get(), nullptr, 0);
        context_->HSSetShader(hull_.Get(), nullptr, 0);
        context_->DSSetShader(domain_.Get(), nullptr, 0);
        context_->GSSetShader(geometry_.Get(), nullptr, 0);
        context_->PSSetShader(pixel_.Get(), nullptr, 0);
        context_->CSSetShader(compute_.Get(), nullptr, 0);
        context_->VSSetConstantBuffers(0, 1, vertexConstants_.GetAddressOf());
        context_->PSSetConstantBuffers(0, 1, pixelConstants_.GetAddressOf());
        context_->CSSetConstantBuffers(0, 1, computeConstants_.GetAddressOf());
        // Outputs first: a view cannot be bound for reading while it is still one.
        context_->CSSetUnorderedAccessViews(0, 1, computeWrite_.GetAddressOf(), nullptr);
        context_->OMSetRenderTargets(D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT, targets_, depth_.Get());
        context_->VSSetShaderResources(0, kViews, vertexViews_);
        context_->PSSetShaderResources(0, kViews, pixelViews_);
        context_->CSSetShaderResources(0, kViews, computeViews_);
        context_->RSSetState(rasterizer_.Get());
        context_->RSSetViewports(viewportCount_, viewports_);
        context_->OMSetBlendState(blend_.Get(), blendFactor_, sampleMask_);
        context_->OMSetDepthStencilState(depthState_.Get(), stencilRef_);
        for (auto* view : vertexViews_) if (view) view->Release();
        for (auto* view : pixelViews_) if (view) view->Release();
        for (auto* view : computeViews_) if (view) view->Release();
        for (auto* target : targets_) if (target) target->Release();
    }

private:
    static constexpr UINT kViews = 4;
    ID3D11DeviceContext* context_;
    ComPtr<ID3D11InputLayout> layout_;
    D3D11_PRIMITIVE_TOPOLOGY topology_{};
    ComPtr<ID3D11VertexShader> vertex_;
    ComPtr<ID3D11HullShader> hull_;
    ComPtr<ID3D11DomainShader> domain_;
    ComPtr<ID3D11GeometryShader> geometry_;
    ComPtr<ID3D11PixelShader> pixel_;
    ComPtr<ID3D11ComputeShader> compute_;
    ComPtr<ID3D11Buffer> vertexConstants_, pixelConstants_, computeConstants_;
    ID3D11ShaderResourceView *vertexViews_[kViews]{}, *pixelViews_[kViews]{}, *computeViews_[kViews]{};
    ComPtr<ID3D11UnorderedAccessView> computeWrite_;
    ComPtr<ID3D11RasterizerState> rasterizer_;
    UINT viewportCount_ = D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE;
    D3D11_VIEWPORT viewports_[D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE]{};
    ID3D11RenderTargetView* targets_[D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT]{};
    ComPtr<ID3D11DepthStencilView> depth_;
    ComPtr<ID3D11BlendState> blend_;
    FLOAT blendFactor_[4]{};
    UINT sampleMask_ = 0;
    ComPtr<ID3D11DepthStencilState> depthState_;
    UINT stencilRef_ = 0;
};

void DrawLamps()
{
    if (!settings.enabled) {
        if (job || gpu.pixel || !worlds.empty()) Release();
        return;
    }
    // Indoors the lamps are kept for the way back out.
    const auto* tes = RE::TES::GetSingleton();
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* cell = player ? player->GetParentCell() : nullptr;
    if (failed || !tes || !tes->worldSpace || !cell || cell->IsInterior()) return;
    ReadWorldInfo();
    UpdateWorlds(RelatedWorlds(tes->worldSpace->GetFormID(), worldInfo).front());

    const auto now = Clock::now();
    const float seconds = std::chrono::duration<float>(now - std::exchange(lastFrame, now)).count();
    const auto* sky = RE::Sky::GetSingleton();
    const float night = sky ? Night(*sky) : 0;
    const auto* grid = tes->gridCells;
    if (night <= 0 || !shaders.pixel || !grid || !grid->dimension) return;
    auto* data = RE::BSGraphics::GetRendererData();
    auto* state = RE::BSGraphics::State::GetSingleton();
    auto* context = data ? reinterpret_cast<ID3D11DeviceContext*>(data->context) : nullptr;
    if (!context || !state) return;
    auto* texture = reinterpret_cast<ID3D11Texture2D*>(data->renderTargets[kMainTemp].texture);
    auto* target = reinterpret_cast<ID3D11RenderTargetView*>(data->renderTargets[kMainTemp].rtView);
    auto* depth = reinterpret_cast<ID3D11ShaderResourceView*>(data->depthStencilTargets[kMainDepth].srViewDepth);
    if (!texture || !target || !depth) return;
    D3D11_TEXTURE2D_DESC desc{};
    texture->GetDesc(&desc);
    if (desc.SampleDesc.Count != 1) return;
    float width = static_cast<float>(desc.Width), height = static_cast<float>(desc.Height);
    if (const auto* manager = RE::BSGraphics::RenderTargetManager::GetSingleton(); manager && manager->IsDynamicResolutionCurrentlyActivated()) {
        width = std::round(width * std::clamp(manager->GetDynamicWidthRatio(), 0.1F, 1.0F));
        height = std::round(height * std::clamp(manager->GetDynamicHeightRatio(), 0.1F, 1.0F));
    }

    using namespace DirectX;
    const auto& camera = WorldCamera(*state);
    const auto& matrices = camera.camViewData;
    const XMMATRIX viewProj(matrices.viewProjMat[0], matrices.viewProjMat[1], matrices.viewProjMat[2], matrices.viewProjMat[3]);
    XMVECTOR determinant, viewDeterminant;
    const auto inverse = XMMatrixInverse(&determinant, viewProj);
    const auto eye = XMMatrixInverse(&viewDeterminant, XMMATRIX(matrices.viewMat[0], matrices.viewMat[1], matrices.viewMat[2], matrices.viewMat[3])).r[3];
    // A menu or map camera leaves an orthographic or empty projection there.
    if (std::abs(XMVectorGetX(determinant)) <= 1e-6F || std::abs(XMVectorGetX(viewDeterminant)) <= 1e-6F || XMVector3IsNaN(eye) || XMVector3IsInfinite(eye)) return;

    ComPtr<ID3D11Device> device;
    context->GetDevice(&device);
    if (!CreateGpu(device.Get())) {
        failed = true;
        spdlog::error("light lod: the GPU resources could not be created; no far lamps");
        return;
    }
    RefreshLiveState();

    View view{.distance = inScene ? std::max(settings.maxDistance, sceneDistance) : settings.maxDistance};
    XMStoreFloat3(reinterpret_cast<XMFLOAT3*>(view.camera), eye);
    view.origin[0] = camera.posAdjust.x, view.origin[1] = camera.posAdjust.y, view.origin[2] = camera.posAdjust.z;
    // Clip y is column 1, whose length is the projection's vertical scale whatever way the view is turned.
    view.focal = height / 2 * XMVectorGetX(XMVector3Length(XMMatrixTranspose(viewProj).r[1]));
    XMStoreFloat4x4(&view.viewProj, viewProj);
    static std::vector<GpuChunk> chunks;
    const auto visible = CollectChunks(context, view, chunks);
    if (chunks.empty()) return;

    Constants constants{.viewProj = view.viewProj};
    XMStoreFloat4x4(&constants.invViewProj, inverse);
    std::ranges::copy(view.camera, constants.camera);
    constants.camera[3] = view.focal;
    std::ranges::copy(view.origin, constants.origin);
    constants.full[0] = width, constants.full[1] = height;
    constants.fade[0] = view.distance;
    // 99% opaque over the weather's fog distance, from where its fog starts.
    const float fogNear = sky->fogDistances[static_cast<std::size_t>(RE::Sky::FogDistance::kNear)];
    const float fogSpan = sky->fogDistances[static_cast<std::size_t>(RE::Sky::FogDistance::kFar)] - fogNear;
    if (std::isfinite(fogSpan) && fogSpan > 1) constants.fade[1] = 4.60517F / fogSpan, constants.fade[2] = std::max(fogNear, 0.0F);
    if (inScene) constants.fade[3] = 1 - std::clamp(sky->fogClamp, 0.0F, 1.0F);
    constants.look[0] = settings.brightness * night, constants.look[1] = settings.size;
    constants.rates[0] = FollowRate(seconds, kVisibilitySeconds), constants.rates[1] = FollowRate(seconds, kPresenceSeconds);
    constants.grid = AttachedCells(*grid);
    context->UpdateSubresource(gpu.constants.Get(), 0, nullptr, &constants, 0, 0);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    if (FAILED(context->Map(gpu.chunks.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return;
    std::memcpy(mapped.pData, chunks.data(), chunks.size() * sizeof(GpuChunk));
    context->Unmap(gpu.chunks.Get(), 0);

    const SavedState saved(context);
    // The depth target comes off the output first: both passes read it.
    context->OMSetRenderTargets(1, &target, nullptr);
    ID3D11ShaderResourceView* views[]{gpu.lampsView.Get(), depth, nullptr, gpu.chunksView.Get()};
    ID3D11UnorderedAccessView* none = nullptr;
    context->CSSetShader(gpu.update.Get(), nullptr, 0);
    context->CSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
    context->CSSetShaderResources(0, 4, views);
    context->CSSetUnorderedAccessViews(0, 1, gpu.shownWrite.GetAddressOf(), nullptr);
    context->Dispatch(static_cast<UINT>(chunks.size()), 1, 1);
    context->CSSetUnorderedAccessViews(0, 1, &none, nullptr);
    if (!visible) return;

    const D3D11_VIEWPORT viewport{0, 0, width, height, 0, 1};
    constexpr float blendFactor[4]{};
    views[2] = gpu.shownView.Get();
    context->RSSetViewports(1, &viewport);
    context->RSSetState(gpu.rasterizer.Get());
    context->OMSetBlendState(gpu.add.Get(), blendFactor, ~0u);
    context->OMSetDepthStencilState(gpu.depthOff.Get(), 0);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(gpu.vertex.Get(), nullptr, 0);
    context->HSSetShader(nullptr, nullptr, 0);
    context->DSSetShader(nullptr, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->PSSetShader(gpu.pixel.Get(), nullptr, 0);
    context->VSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
    context->VSSetShaderResources(0, 4, views);
    context->PSSetConstantBuffers(0, 1, gpu.constants.GetAddressOf());
    context->PSSetShaderResources(0, 4, views);
    context->DrawInstanced(6, visible * kChunkLamps, 0, 0);
}

void Draw()
{
    const std::scoped_lock lock(mutex);
    try {
        DrawLamps();
    } catch (const std::exception& e) {
        failed = true;
        spdlog::error("light lod: {}; no far lamps", e.what());
    }
}

using ImagespaceFn = void (*)(void*);
ImagespaceFn originalImagespace{};

// Everything the depth covers is drawn, and the image-space effects (exposure, bloom, tone map, TAA) come next.
void Imagespace(void* self)
{
    Draw();
    originalImagespace(self);
}

// Nothing runs in a plain game: only once a mod has worlds or lamps to show and no renderer draws them.
void InstallHook()
{
    if (hooked || renderer || !settings.enabled || scene.empty()) return;
    hooked = true;
    if (GetModuleHandleW(L"F4FS.dll")) {
        spdlog::warn("light lod: this Fusion Shaders draws its own far lamps, of the current world only; update it to see the other worlds'");
        return;
    }
    hooks::Install({RE::ID::DrawWorld::Render_UI, &Imagespace, reinterpret_cast<void**>(&originalImagespace)}, "light lod");
}

void SetScene(const Scene& from)
{
    const std::scoped_lock lock(mutex);
    ReadWorldInfo();
    const bool first = scene.empty();
    scene.clear();
    sceneDistance = from.distance;
    for (const auto& world : from.worlds) {
        auto& placed = scene.emplace_back(Group{RelatedWorlds(world.id, worldInfo).front(), world.west, world.south, world.east, world.north});
        std::ranges::copy(world.origin, placed.origin);
        placed.placesTiles = world.placesTiles;
    }
    InstallHook();
    // The main menu is a good time to read the plugins.
    if (first && !scene.empty()) F4SE::GetTaskInterface()->AddTask([] {
        const std::scoped_lock lock(mutex);
        if (settings.enabled && (renderer || originalImagespace) && !scene.empty()) UpdateWorlds(scene.front().group.root);
    });
}

void SetTile(std::uint64_t key, double x, double y, std::span<const Lamp> lamps)
{
    Tile tile{x, y, {}};
    for (const auto& lamp : lamps) tile.batch.lamps.push_back(MakeLamp({lamp.x, lamp.y, lamp.z}, lamp.radius, lamp.color, lamp.fade));
    Arrange(tile.batch);
    const std::scoped_lock lock(mutex);
    if (const auto old = tiles.find(key); old != tiles.end()) FreeSlots(old->second.batch);
    tiles.insert_or_assign(key, std::move(tile));
}

void RemoveTile(std::uint64_t key)
{
    const std::scoped_lock lock(mutex);
    const auto found = tiles.find(key);
    if (found == tiles.end()) return;
    FreeSlots(found->second.batch);
    tiles.erase(found);
}

void Attach(const Renderer& from)
{
    const std::scoped_lock lock(mutex);
    renderer = from;
    settings.enabled = false;  // until it says otherwise
    spdlog::info("light lod: Fusion Shaders draws the far lamps");
}

void Configure(const Settings& from)
{
    const std::scoped_lock lock(mutex);
    settings = Sanitize(from);
}

void DeviceLost()
{
    const std::scoped_lock lock(mutex);
    ReleaseGpu();
    failed = false;
}
}

void Publish()
{
    static constexpr Api api{sizeof(Api), &SetScene, &SetTile, &RemoveTile, &Attach, &Configure, &Draw, &DeviceLost};
    ReadSettings();
    api::Publish(kApi, &api);
}

void ForgetLiveState()
{
    const std::scoped_lock lock(mutex);
    for (auto& [group, batch] : worlds) {
        for (std::size_t i = 0; i < batch.live.size(); ++i) batch.lamps[i].on = LiveOn(batch.live[i], {.startsOff = batch.live[i].startsOff}, {});
        for (auto& slot : batch.slots) slot.stale = true;
    }
}

bool Attached()
{
    const std::scoped_lock lock(mutex);
    return renderer.has_value();
}

void ReadSettings()
{
    const auto toml = FrameworkToml().Load();
    const std::scoped_lock lock(mutex);
    if (renderer) return;
    constexpr Settings defaults;
    settings = Sanitize({toml.GetBool("LightLOD", "bEnabled", defaults.enabled), static_cast<float>(toml.GetFloat("LightLOD", "fBrightness", defaults.brightness)),
        static_cast<float>(toml.GetFloat("LightLOD", "fSize", defaults.size)), static_cast<float>(toml.GetFloat("LightLOD", "fMaxDistance", defaults.maxDistance))});
    InstallHook();
}
}
