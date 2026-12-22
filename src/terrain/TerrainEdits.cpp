#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/TerrainEdits.h"
#include "TerrainEdits.h"
#include "../GameIDs.h"
#include "../fixes/PatchRuntime.h"
#include <DirectXPackedVector.h>
#include <REL/Trampoline.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

namespace fusionframework::terrain {
namespace {
using namespace DirectX::PackedVector;
using World = RE::hknpBSWorld;
using Cell = RE::TESObjectCELL;
using Graphic = RE::BSGraphics::TriShape;
constexpr float havokScale = 0.0142875f;
constexpr int width = 17;
constexpr int count = width * width;

struct LandVertex {
    HALF x, y, z, w;
    HALF uv[2];
    std::uint8_t normal[4], tangent[4], color[4], weights[8];
};
static_assert(sizeof(LandVertex) == 32);

Graphic* upload(RE::BSTriShape& geo, void* vertices, std::uint32_t bytes, std::span<const std::uint16_t> indices = {})
{
    auto* data = RE::BSGraphics::GetRendererData();
    if (!data) return nullptr;
    auto* renderer = reinterpret_cast<RE::BSGraphics::Renderer*>(reinterpret_cast<std::byte*>(data)
        - offsetof(RE::BSGraphics::Renderer, data));
    auto* buffer = static_cast<Graphic*>(geo.rendererData)->indexBuffer;
    if (!indices.empty()) {
        using Create = RE::BSGraphics::IndexBuffer* (*)(RE::BSGraphics::Renderer*,std::uint32_t,const std::uint16_t*);
        static REL::Relocation<Create> create{ids::DenseLand::CreateIndexBuffer};
        buffer = create(renderer,static_cast<std::uint32_t>(indices.size()),indices.data());
        if (!buffer) return nullptr;
    }
    return renderer->CreateTriShape(bytes,vertices,geo.vertexDesc.desc,buffer);
}

struct Tile {
    RE::NiPointer<RE::BSTriShape> mesh;
    void* original;
    void* replacement;
};

// The physical grid is 17 x 17 even when the renderer draws dense 65 x 65 terrain.
struct Field {
    std::byte base[0xF0];
    std::uint16_t* samples;
    int size;
    std::byte tags[24];
    float min, step;
};
static_assert(offsetof(Field,min)==0x114);

struct Patch {
    RE::NiPointer<RE::BSTriShape> mesh;
    Graphic* replacement{};
    void* original{};
    float radius{}, displacement{};
    RE::hkRefPtr<RE::hknpShape> shape;
    RE::hknpBodyId id{};
    std::array<std::uint16_t, count> samples;
    float min{}, step{};

    Field& field() const { return *reinterpret_cast<Field*>(shape.get()); }

    bool live(World& world) const
    {
        const auto& bodies = world.m_bodyManager.m_bodies;
        if (id.m_value >= static_cast<unsigned>(bodies.size())) return false;
        const auto& body = bodies[id.m_value];
        return body.m_id.m_value == id.m_value && body.m_shape == shape.get() &&
            body.m_motionId.m_value == 0 && body.m_broadPhaseId != 0xFFFFFFFF &&
            (body.m_collisionFilterInfo & 127) == std::to_underlying(RE::COL_LAYER::kGround);
    }

    void rebuild(World& world, bool attached) const
    {
        static REL::Relocation<void(*)(RE::hknpShape*)> updateTree{ids::TerrainEdits::BuildMinMaxTree};
        static REL::Relocation<void(*)(World*,RE::hknpBodyId,const RE::hknpShape*)> refresh{ids::Precombined::WorldSetBodyShape};
        updateTree(shape.get());
        // A detached Havok body can still point at the retained shape after its motion is gone.
        if (attached && live(world)) refresh(&world,id,shape.get());
        else spdlog::info("Restored retained field without touching detached body {}",id.m_value);
    }
};

struct WriteLock {
    World& world;
    explicit WriteLock(World& w) : world(w) { world.m_worldLock.lock_write(); }
    ~WriteLock() { world.m_worldLock.unlock_write(); }
};

struct Cut {
    const Region& area;
    using Site = std::vector<Cell*>;
    std::vector<Patch> patches;
    std::vector<Tile> tiles;
    RE::hkRefPtr<World> active;

    explicit Cut(const Region& region) : area(region), patches(region.columns * region.rows) {}

    int originX(int i) const { return area.left + 2048*(i/area.rows); }
    int originY(int i) const { return area.bottom + 2048*(i%area.rows); }
    int quadrant(int i) const { return ((originX(i)&2048) + 2*(originY(i)&2048))/2048; }

    Graphic* excavate(RE::BSTriShape& geo, float& displacement)
    {
        auto* src = static_cast<Graphic*>(geo.rendererData);
        const auto n = geo.numVertices;
        if (!src || !src->indexBuffer || !src->vertexBuffer || !src->vertexBuffer->data ||
            geo.vertexDesc.desc != 0x000BB00605430208 || (n != 289 && n != 4485) ||
            src->vertexBuffer->dataSize != n*sizeof(LandVertex)) return nullptr;
        const auto base = geo.world.translate;
        std::vector<LandVertex> vertices(n);
        auto bytes = static_cast<std::uint32_t>(vertices.size()*sizeof(LandVertex));
        std::memcpy(vertices.data(), src->vertexBuffer->data, bytes);
        for (int i=0; i<n; ++i) {
            auto& v = vertices[i];
            const float x = base.x + XMConvertHalfToFloat(v.x);
            const float y = base.y + XMConvertHalfToFloat(v.y);
            const float skirt = i >= 65*65 ? 32.f : 0.f;
            const float original = base.z + XMConvertHalfToFloat(v.z) + skirt;
            const float z = area.height(x,y,original);
            if (z == original) continue;
            displacement = std::max(displacement,std::abs(z-original));
            v.z = XMConvertFloatToHalf(z - base.z - skirt);
            const float dx = z-area.height(x+8,y,original);
            const float dy = area.height(x,y-4,original)-area.height(x,y+4,original);
            const float scale = 127.f/std::sqrt(dx*dx+dy*dy+64);
            v.normal[0] = static_cast<std::uint8_t>(128+dx*scale);
            v.normal[1] = static_cast<std::uint8_t>(128+dy*scale);
            v.normal[2] = static_cast<std::uint8_t>(128+8*scale);
        }
        return upload(geo,vertices.data(),bytes);
    }

    // Moving the distant terrain down leaves a vertical curtain across the bore at the edge of the cut.
    void clearLod(RE::NiAVObject* object)
    {
        if (!object) return;
        if (auto* node = object->IsNode()) {
            for (auto& child : node->children) clearLod(child.get());
            return;
        }
        auto* mesh = object->IsTriShape();
        if (!mesh || !mesh->rendererData || mesh->vertexDesc.desc!=0x300000000203 ||
            mesh->world.scale!=4 || mesh->name!="Land") return;
        const auto& bound = mesh->worldBound;
        const float margin = bound.fRadius + 4096;
        if (bound.center.x < area.left-margin || bound.center.x > area.left+2048*area.columns+margin ||
            bound.center.y < area.bottom-margin || bound.center.y > area.bottom+2048*area.rows+margin) return;
        auto* src = static_cast<Graphic*>(mesh->rendererData);
        auto* buffer = src->vertexBuffer;
        const auto n = mesh->numVertices;
        struct Vertex { HALF x,y,z,w,u,v; };
        if (!buffer || !buffer->data || buffer->dataSize!=n*sizeof(Vertex) || !src->indexBuffer) return;
        if (std::ranges::any_of(tiles,[&](const auto& tile){return tile.replacement == src;})) return;
        const auto* ib = src->indexBuffer;
        const auto triangles = mesh->numTriangles;
        if (!ib->data || !triangles || triangles > ib->dataSize/6) {
            spdlog::warn("Distant land missing indices: {} triangles, {} bytes, resident={}",triangles,ib->dataSize,ib->data!=nullptr);
            return;
        }
        const auto* vertices = static_cast<const Vertex*>(buffer->data);
        std::vector<bool> cut(n);
        for (int i=0; i<n; ++i) {
            const auto& v = vertices[i];
            auto pos = mesh->world * RE::NiPoint3{XMConvertHalfToFloat(v.x), XMConvertHalfToFloat(v.y), XMConvertHalfToFloat(v.z)};
            cut[i] = area.maskLod(pos.x,pos.y);
        }
        const auto* first = static_cast<const std::uint16_t*>(ib->data);
        std::vector<std::uint16_t> indices(first,first+3*triangles);
        int changed = 0;
        for (std::size_t i=0; i<indices.size(); i+=3) {
            const auto a = indices[i], b = indices[i+1], c = indices[i+2];
            if (a>=n || b>=n || c>=n) return;
            if (!cut[a] && !cut[b] && !cut[c]) continue;
            indices[i+1] = indices[i+2] = a;
            ++changed;
        }
        if (!changed) return;
        if (auto* next = upload(*mesh, buffer->data, buffer->dataSize, indices)) {
            tiles.push_back({RE::NiPointer<RE::BSTriShape>(mesh),src,next});
            mesh->rendererData = next;
            spdlog::info("Masked {} distant terrain triangles",changed);
        }
    }

    void restore()
    {
        if (!active) return;
        auto* resources = RE::BSShaderResourceManager::GetSingleton();
        for (auto& tile : tiles) {
            if (tile.mesh->rendererData == tile.replacement) {
                tile.mesh->rendererData = tile.original;
                resources->DecRefTriShape(tile.replacement);
            } else {
                resources->DecRefTriShape(tile.original);
            }
        }
        tiles.clear();
        const auto cells = attached();
        {
            WriteLock lock(*active);
            for (int i=0; i<std::ssize(patches); ++i) {
                auto& p = patches[i];
                auto& f = p.field();
                std::copy(p.samples.begin(), p.samples.end(), f.samples);
                f.min = p.min;
                f.step = p.step;
                auto* cell = cells[i];
                const bool present = cell && cell->cellLand->loadedData->geom[quadrant(i)].get()==p.mesh.get();
                p.rebuild(*active,present);
                if (p.mesh->rendererData == p.replacement) {
                    p.mesh->rendererData = p.original;
                    p.mesh->modelBound.fRadius = p.radius;
                    resources->DecRefTriShape(p.replacement);
                } else {
                    resources->DecRefTriShape(p.original);
                }
                p.replacement = nullptr;
                p.mesh = nullptr;
                p.shape = nullptr;
            }
        }
        active = nullptr;
        spdlog::info("Restored original terrain buffers and heightfields at {},{}",area.left,area.bottom);
    }

    Site attached()
    {
        Site cells(patches.size());
        auto* tes = RE::TES::GetSingleton();
        auto* grid = tes ? tes->gridCells : nullptr;
        if (!grid) return cells;
        for (int x=0; x<grid->dimension; ++x) {
            for (int y=0; y<grid->dimension; ++y) {
                auto* cell = grid->GetCell(x,y);
                auto* land = cell && cell->IsAttached() ? cell->cellLand : nullptr;
                auto* data = land ? land->loadedData : nullptr;
                if (!data) continue;
                for (int i=0; i<std::ssize(patches); ++i)
                    if ((originX(i)&~4095) == data->cellX*4096 && (originY(i)&~4095) == data->cellY*4096)
                        cells[i] = cell;
            }
        }
        return cells;
    }

    bool open(const Site& cells)
    {
        auto* havok = cells[0]->GetbhkWorld();
        if (!havok || !havok->m_worldNP || !RE::BSShaderResourceManager::GetSingleton()) return false;
        auto& world = *havok->m_worldNP;
        for (int i=0; i<std::ssize(patches); ++i) {
            auto& p = patches[i];
            auto& cell = *cells[i];
            if (!cell.GetbhkWorld() || cell.GetbhkWorld()->m_worldNP.get() != &world) return false;
            p.mesh = cell.cellLand->loadedData->geom[quadrant(i)];
            if (!p.mesh) return false;
            p.displacement = 0;
            p.replacement = excavate(*p.mesh,p.displacement);
            if (!p.replacement) {
                spdlog::warn("No terrain vertex buffer at {},{} ({} vertices)",originX(i),originY(i),p.mesh->numVertices);
                return false;
            }
        }
        WriteLock lock(world);
        // A ray at the quadrant centre can hit scenery before the heightfield.
        const auto& bodies = world.m_bodyManager.m_bodies;
        for (int j=0; j<bodies.size(); ++j) {
            const auto& body = bodies[j];
            if (body.m_id.m_value != j || !body.m_shape || body.m_motionId.m_value != 0 ||
                body.m_broadPhaseId == 0xFFFFFFFF ||
                (body.m_collisionFilterInfo & 127) != std::to_underlying(RE::COL_LAYER::kGround)) continue;
            const auto t = body.m_transform.m_translation;
            for (int i=0; i<std::ssize(patches); ++i) {
                if (std::abs(t.x/havokScale-originX(i)) > .1f || std::abs(t.y/havokScale-originY(i)-2048) > .1f ||
                    std::abs(t.z) > .001f || body.m_shape->GetType()!=RE::hknpShapeType::Enum::kCompressedHeightField) continue;
                auto& p = patches[i];
                if (p.shape) return false;
                p.id = body.m_id;
                p.shape = const_cast<RE::hknpShape*>(body.m_shape);
                if (p.field().size!=count || !p.field().samples) return false;
            }
        }
        if (std::ranges::any_of(patches,[](const Patch& p){return !p.shape;})) return false;
        for (int i=0; i<std::ssize(patches); ++i) {
            auto& p = patches[i];
            auto& f = p.field();
            p.min = f.min;
            p.step = f.step;
            std::copy_n(f.samples,count,p.samples.begin());
            std::array<float,count> heights;
            // Havok rows start at the north edge and run south. Render rows run north.
            for (int j=0; j<count; ++j) {
                const float x = originX(i)+128*(j%width);
                const float y = originY(i)+2048-128*(j/width);
                heights[j] = area.height(x,y,p.min+p.step*p.samples[j]);
            }
            const auto [low,high] = std::ranges::minmax(heights);
            if (low < f.min || high > f.min + 65535*f.step || f.step <= 0) {
                f.min = low;
                f.step = high > low ? (high-low)/65535 : 1.f;
            }
            for (int j=0; j<count; ++j)
                f.samples[j] = static_cast<std::uint16_t>(std::clamp(std::lround((heights[j]-f.min)/f.step),0L,65535L));
            p.rebuild(world,true);
            p.radius = p.mesh->modelBound.fRadius;
            p.mesh->modelBound.fRadius = p.radius + p.displacement;
            p.original = std::exchange(p.mesh->rendererData, p.replacement);
        }
        active = &world;
        return true;
    }

    void discard()
    {
        for (auto& p : patches) {
            if (p.replacement) RE::BSShaderResourceManager::GetSingleton()->DecRefTriShape(p.replacement);
            p.replacement = nullptr;
            p.mesh = nullptr;
            p.shape = nullptr;
        }
    }

    bool apply()
    {
        const auto cells = attached();
        const bool here = !std::ranges::count(cells,nullptr);
        if (active) {
            bool same = here;
            for (int i=0; same && i<std::ssize(patches); ++i) {
                const auto* havok = cells[i]->GetbhkWorld();
                same = havok && havok->m_worldNP.get() == active.get()
                    && cells[i]->cellLand->loadedData->geom[quadrant(i)].get() == patches[i].mesh.get()
                    && patches[i].mesh->rendererData == patches[i].replacement;
            }
            if (same) return true;
            restore();
        }
        if (!here) return false;
        if (!open(cells)) {
            discard();
            return false;
        }
        if (area.maskLod) clearLod(RE::TES::GetSingleton()->lodLandRoot);
        spdlog::info("Terrain edit at {},{}: {} quadrants, {} vertices on first mesh",area.left,area.bottom,patches.size(),patches[0].mesh->numVertices);
        return true;
    }
};

std::map<const Region*,Cut> edits;

bool Apply(const Region& area)
{
    if (!area.height || area.left%2048 || area.bottom%2048 || area.columns <= 0 || area.rows <= 0) return false;
    auto it = edits.find(&area);
    if (it == edits.end()) {
        const auto* tes = RE::TES::GetSingleton();
        const auto* grid = tes ? tes->gridCells : nullptr;
        if (!grid || area.columns > 2*grid->dimension || area.rows > 2*grid->dimension) return false;
        for (const auto& [other,cut] : edits) {
            // Distant meshes span multiple cells. Never stack two replacement buffers on one tile.
            if (area.maskLod && other->maskLod) return false;
            if (area.left < other->left+2048*other->columns && area.left+2048*area.columns > other->left &&
                area.bottom < other->bottom+2048*other->rows && area.bottom+2048*area.rows > other->bottom) return false;
        }
        it = edits.try_emplace(&area,area).first;
    }
    if (it->second.apply()) return true;
    edits.erase(it);
    return false;
}

void Restore(const Region& area)
{
    if (auto it = edits.find(&area); it != edits.end()) {
        it->second.restore();
        edits.erase(it);
    }
}

std::mutex passageLock;
std::vector<Passage> passages;

bool Floor(float x, float y, float z, float& floor)
{
    const std::scoped_lock lock{passageLock};
    for (auto passage : passages)
        if (passage(x,y,z,floor)) return true;
    return false;
}

// Actor::Move rescues actors more than one cell below LAND, even on solid ground.
bool MoveGround(RE::TES* tes, const RE::NiPoint3& at, float& height)
{
    static REL::Relocation<decltype(&MoveGround)> original{ids::TerrainEdits::LandHeight};
    const bool found = original(tes,at,height);
    float floor;
    if (found && height-at.z > 4096 && Floor(at.x,at.y,at.z,floor)) height = floor;
    return found;
}

// Surface ponds otherwise fill the entire column below the water plane.
using WaterHeight = bool(*)(Cell*,const RE::NiPoint3&,float&,RE::ObjectRefHandle*);
WaterHeight originalWater{};
bool Water(Cell* cell, const RE::NiPoint3& at, float& height, RE::ObjectRefHandle* source)
{
    float floor;
    if (Floor(at.x,at.y,at.z,floor)) {
        height = -FLT_MAX;
        return false;
    }
    return originalWater(cell,at,height,source);
}

bool InstallPassages()
{
    using namespace ids::TerrainEdits;
    const auto address = [](const REL::VariantID& id){return REL::Relocation<std::uintptr_t>{id}.address();};
    const auto ground = address(MoveActor)+GroundCheck.offset();
    std::int32_t offset;
    std::memcpy(&offset,reinterpret_cast<void*>(ground+1),sizeof(offset));
    if (*reinterpret_cast<std::uint8_t*>(ground)!=0xE8 || ground+5+offset!=address(LandHeight)) {
        spdlog::warn("Terrain passages unavailable: Actor::Move ground check changed");
        return false;
    }
    if (!hooks::Install({CellWaterHeight,reinterpret_cast<void*>(&Water),
            reinterpret_cast<void**>(&originalWater)},"Terrain passages")) return false;
    static REL::Trampoline trampoline{"Terrain passages"};
    trampoline.create(32);
    trampoline.write_call<5>(ground,&MoveGround);
    return true;
}

bool RegisterPassage(Passage passage)
{
    if (!passage) return false;
    static const bool installed = InstallPassages();
    if (!installed) return false;
    const std::scoped_lock lock{passageLock};
    if (std::ranges::find(passages,passage)==passages.end()) passages.push_back(passage);
    return true;
}
}

bool InPassage(const RE::hknpBody& body)
{
    if ((body.m_collisionFilterInfo & 127) != std::to_underlying(RE::COL_LAYER::kCharController)) return false;
    const auto& t = body.m_transform.m_translation;
    float floor;
    return Floor(t.x/havokScale,t.y/havokScale,t.z/havokScale,floor);
}

void Publish()
{
    if (!fusionfixes::VerifiedRuntime("Terrain edits")) return;
    static const Api table{sizeof(Api),Apply,Restore,RegisterPassage,RegisterGrassMask};
    api::Publish(kApi,&table);
}
}
