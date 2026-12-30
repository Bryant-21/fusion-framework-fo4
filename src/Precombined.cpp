#include "fusionframework/PrecombinedParts.h"

#include "fusionframework/FileSize.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/precombined/MeshIndex.h"
#include "fusionframework/precombined/PreVisRuntime.h"

#include "CellScenery.h"
#include "GameIDs.h"
#include "ModelShapes.h"
#include "PrecombinedInternal.h"
#include "fixes/PatchRuntime.h"

#include <F4SE/Interfaces.h>
#include <spdlog/spdlog.h>

#include <chrono>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

extern "C" __declspec(dllexport) const fusionframework::precombined::previs::Service* FusionFramework_GetPreVisV1()
{
    return fusionframework::precombined::previs::runtime::Install();
}

namespace fusionframework::precombined {
namespace {
Vec3 ToVec(const RE::NiPoint3& p) { return {p.x, p.y, p.z}; }

// --- The mask over a cell's merged collision ---------------------------------------------------------------------

struct MaskedShape : RE::hknpShape {
    const RE::hknpShape* core;  // 30
    std::int32_t coreSize;      // 38
    void* mask;                 // 40
    std::byte wrapper[0x10];    // 48
    void* signals[2];           // 58
    std::int32_t maskSize;      // 68
};
static_assert(sizeof(MaskedShape) == 0x70);

// hknpShape's 30 virtuals, then hknpMaskedShape::resetMask and commitChanges.
constexpr std::size_t kCommitChanges = 31;
// hknpShapeKeyMask: deleting destructor, hkBaseObject's, then this.
constexpr std::size_t kSetShapeKeyEnabled = 2;

template <class R, class... Args>
R CallVirtual(void* object, std::size_t slot, Args... args)
{
    return reinterpret_cast<R (*)(void*, Args...)>((*reinterpret_cast<void***>(object))[slot])(object, args...);
}

// One cell's merged mesh wrapped in a mask. The node keeps the physics file's memory, and so the wrapped mesh, alive.
struct Mask {
    RE::NiPointer<RE::NiAVObject> node;
    RE::NiPointer<RE::bhkWorld> world;
    RE::bhkNPCollisionObject* object = nullptr;
    MaskedShape* shape = nullptr;
    // Triangles opened through SetPassable, and those hidden references hold open (how many each).
    std::unordered_set<std::uint32_t> open;
    std::unordered_map<std::uint32_t, std::uint32_t> held;
    // The hidden references whose triangles are held in this mask.
    std::vector<RE::TESFormID> holders;
};
// Never destroyed: at exit the engine is already gone.
auto& masks = *new std::vector<Mask>;

struct WriteLock {
    explicit WriteLock(RE::hknpBSWorld& world) : world(world) { world.m_worldLock.lock_write(); }
    ~WriteLock() { world.m_worldLock.unlock_write(); }
    WriteLock(const WriteLock&) = delete;
    WriteLock& operator=(const WriteLock&) = delete;
    RE::hknpBSWorld& world;
};

void SetBodyShape(RE::hknpBSWorld& world, RE::hknpBodyId body, const RE::hknpShape* shape)
{
    static REL::Relocation<void (*)(RE::hknpWorld*, RE::hknpBodyId, const RE::hknpShape*)> set{ids::Precombined::WorldSetBodyShape};
    set(&world, body, shape);
}

Mask* MaskOf(const RE::NiAVObject* node)
{
    const auto found = std::ranges::find_if(masks, [&](const Mask& m) { return m.node.get() == node; });
    return found == masks.end() ? nullptr : &*found;
}

std::vector<RE::bhkNPCollisionObject*> ObjectsUnder(RE::NiAVObject* root)
{
    std::vector<RE::bhkNPCollisionObject*> found;
    const auto visit = [&](this auto&& self, RE::NiAVObject* object) -> void {
        if (!object) return;
        if (auto* collision = netimmerse_cast<RE::bhkNPCollisionObject*>(object->collisionObject.get())) found.push_back(collision);
        if (auto* node = object->IsNode())
            for (auto& child : node->children) self(child.get());
    };
    visit(root);
    return found;
}

Mask* PutOn(const RE::TESObjectCELL& cell, const Merged& merged)
{
    auto* world = cell.GetbhkWorld();
    auto* np = world ? world->m_worldNP.get() : nullptr;
    if (!np) return nullptr;
    const auto id = merged.object->GetBody()->m_id;
    if (auto* mask = MaskOf(merged.node.get())) {
        if (merged.object->GetBody()->m_shape != mask->shape) {
            const WriteLock lock(*np);
            SetBodyShape(*np, id, mask->shape);
            mask->object = merged.object;
            mask->world.reset(world);
        }
        return mask;
    }
    auto* memory = RE::hkMemoryRouter::GetInstancePtr()->heap->BlockAlloc(sizeof(MaskedShape));
    if (!memory) return nullptr;
    static REL::Relocation<MaskedShape* (*)(void*, const RE::hknpShape*)> construct{ids::Precombined::MaskedShapeConstruct};
    auto* shape = construct(memory, merged.mesh);
    // The constructor leaves the materials null: without them every impact on the cell's ground has none.
    shape->m_properties = merged.mesh->m_properties;
    {
        const WriteLock lock(*np);
        SetBodyShape(*np, id, shape);
    }
    spdlog::debug("precombined: cell {:08X}: its merged collision wears a mask", cell.GetFormID());
    auto& made = masks.emplace_back();
    made.node = merged.node;
    made.world.reset(world);
    made.object = merged.object;
    made.shape = shape;
    return &made;
}

// Sets `keys` of the mask as SetPassable and the hidden references say, and commits. Under the world's write lock.
void Commit(Mask& mask, std::span<const std::uint32_t> keys)
{
    for (const auto key : keys) CallVirtual<void>(mask.shape->mask, kSetShapeKeyEnabled, key, !mask.open.contains(key) && !mask.held.contains(key));
    CallVirtual<bool>(mask.shape, kCommitChanges);
}

void DropUnusedMasks()
{
    std::erase_if(masks, [](Mask& m) {
        if (m.node->refCount > 1) return false;
        const WriteLock lock(*m.world->m_worldNP.get());
        // The body goes back to its own mesh first, if it still wears the mask. The lent properties belong to that mesh:
        // a shape's destructor deletes its own, so they are taken back before the mask's.
        if (const auto* body = m.object->GetBody(); body && body->m_shape == m.shape) SetBodyShape(lock.world, body->m_id, m.shape->core);
        m.shape->m_properties = nullptr;
        m.shape->RemoveReference();
        return true;
    });
}

// --- Hidden references -------------------------------------------------------------------------------------------

// How far around a reference's bounds its share of the merged collision may reach, game units.
constexpr float kCollisionSlack = 8.0F;
constexpr std::uint32_t kRecord = 'PCHD';

struct Entry {
    std::string owner;
    bool revealed = false;
    // Found once a session: the same physics file gives the same triangles whenever the cell comes back.
    std::optional<std::vector<std::uint32_t>> keys;
    // Its collision was a body of its own, let through for the roots below.
    bool body = false;
    std::vector<const void*> bodyRoots;
    std::optional<Search> search;
    std::vector<Edit> edits;
    // The roots the edits are for. Others: the cell came back with new buffers.
    std::vector<const void*> roots;
    // An older version of the reference, which itself may be anywhere.
    std::optional<internal::Baked> baked;
    std::optional<std::vector<DrawnShape>> shapes;
    bool open = false;
};
// Never destroyed: at exit the engine is already gone.
auto& hidden = *new std::unordered_map<RE::TESFormID, Entry>;
bool awake = false;
float sinceDrop = 0;

std::mutex bakedLock;
// By cell: what was asked for since the last frame. Forgetting comes first.
auto& asked = *new std::unordered_map<std::uint32_t, std::pair<bool, std::vector<internal::Baked>>>;
std::atomic<bool> anyAsked{};

Place PlaceOf(const RE::TESObjectREFR& ref)
{
    return {ToVec(ref.data.location), RefRotation(ToVec(ref.data.angle)), ref.refScale ? static_cast<float>(ref.refScale) / 100.0F : 1.0F};
}

Aabb BoundsOf(const RE::TESBoundObject& base)
{
    const auto& b = base.boundData;
    return {{static_cast<float>(b.boundMin.x), static_cast<float>(b.boundMin.y), static_cast<float>(b.boundMin.z)},
        {static_cast<float>(b.boundMax.x), static_cast<float>(b.boundMax.y), static_cast<float>(b.boundMax.z)}};
}

// Where an entry's merged copy stands.
struct Subject {
    RE::TESObjectCELL* cell = nullptr;
    const RE::TESBoundObject* base = nullptr;
    Place place;
};

std::optional<Subject> SubjectOf(RE::TESFormID id, const Entry& entry)
{
    Subject at;
    if (entry.baked) {
        at = {RE::TESForm::GetFormByID<RE::TESObjectCELL>(entry.baked->cell), RE::TESForm::GetFormByID<RE::TESBoundObject>(entry.baked->base), entry.baked->place};
    } else if (auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id)) {
        at = {ref->GetParentCell(), ref->GetObjectReference(), PlaceOf(*ref)};
    }
    return at.cell && at.base ? std::optional{at} : std::nullopt;
}

// Whether a newer version of a baked object no longer fills its old place.
bool Gone(RE::TESFormID id, const internal::Baked& baked)
{
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
    const auto* base = ref ? ref->GetObjectReference() : nullptr;
    if (!base || base->GetFormID() != baked.base || ref->IsDisabled() || ref->IsDeleted()) return true;
    const auto now = PlaceOf(*ref);
    return !((now.origin - baked.place.origin).Length() < 1 && std::abs(now.scale - baked.place.scale) < 0.01F &&
        (now.rotation.c0 - baked.place.rotation.c0).Length() + (now.rotation.c2 - baked.place.rotation.c2).Length() < 0.02F);
}

// The bounds of a building hold everything in it. What belongs to a smaller merged object inside stays solid.
void SpareOthers(std::vector<std::uint32_t>& keys, const MeshIndex& index, RE::TESFormID id, const RE::TESObjectCELL& cell, const Place& place, const Aabb& bounds)
{
    const auto* combined = cell.extraList ? cell.extraList->GetByType<CombinedRefs>() : nullptr;
    if (!combined || keys.empty()) return;
    const auto around = place.Around(bounds);
    const float size = (bounds.max - bounds.min).Length() * place.scale;
    std::unordered_set<std::uint32_t> spared;
    for (const auto* other : combined->loaded) {
        const auto* base = other ? other->GetObjectReference() : nullptr;
        if (!base || other->GetFormID() == id) continue;
        const auto its = BoundsOf(*base);
        const auto at = PlaceOf(*other);
        if ((its.max - its.min).Length() * at.scale >= size || !around.Meets(at.Around(its))) continue;
        spared.insert_range(index.Inside(at, std::span(&its, 1), kCollisionSlack));
    }
    std::erase_if(keys, [&](std::uint32_t key) { return spared.contains(key); });
}

// Holds the reference's triangles open in the cell's mask, if they are not already. False when it has none there.
bool HoldCollision(RE::TESFormID id, const Subject& at, Entry& entry)
{
    const auto& cell = *at.cell;
    const auto merged = MergedOf(cell);
    if (merged && !entry.keys) {
        const Aabb bounds = BoundsOf(*at.base);
        const MeshIndex index(merged->mesh, merged->origin);
        entry.keys = index.Inside(at.place, std::span(&bounds, 1), kCollisionSlack);
        if (entry.baked) SpareOthers(*entry.keys, index, id, cell, at.place, bounds);
        spdlog::info("precombined: {:08X}: {} triangles of its cell's merged collision", id, entry.keys->size());
    }
    if (entry.keys && !entry.keys->empty()) {
        if (!merged) return false;
        if (const auto* mask = MaskOf(merged->node.get()); mask && std::ranges::contains(mask->holders, id) && merged->object->GetBody()->m_shape == mask->shape) return true;
        auto* mask = PutOn(cell, *merged);
        if (!mask) return false;
        if (!std::ranges::contains(mask->holders, id)) {
            mask->holders.push_back(id);
            for (const auto key : *entry.keys) ++mask->held[key];
        }
        const WriteLock lock(*mask->world->m_worldNP.get());
        Commit(*mask, *entry.keys);
        return true;
    }
    // Looked for once a set of roots: the walk is too long for every frame.
    auto roots = Roots(cell);
    if (roots == entry.bodyRoots) return entry.body;
    entry.body = SetBodyPassable(cell, at.place, at.place.Around(BoundsOf(*at.base)), true);
    entry.bodyRoots = std::move(roots);
    return entry.body;
}

void ReleaseCollision(RE::TESFormID id, Entry& entry, const std::optional<Subject>& at)
{
    for (auto& mask : masks) {
        if (!entry.keys || !std::ranges::contains(mask.holders, id)) continue;
        std::erase(mask.holders, id);
        for (const auto key : *entry.keys)
            if (const auto held = mask.held.find(key); held != mask.held.end() && --held->second == 0) mask.held.erase(held);
        const WriteLock lock(*mask.world->m_worldNP.get());
        Commit(mask, *entry.keys);
    }
    if (entry.body && at && Roots(*at->cell) == entry.bodyRoots)
        SetBodyPassable(*at->cell, at->place, at->place.Around(BoundsOf(*at->base)), false);
    entry.body = false;
    entry.bodyRoots.clear();
}

void CloseView(RE::TESFormID id, Entry& entry)
{
    if (std::exchange(entry.revealed, false)) previs::runtime::Set(&hidden, id, nullptr, 0);
}

void Unhide(RE::TESFormID id, Entry& entry)
{
    CloseView(id, entry);
    const auto at = SubjectOf(id, entry);
    if (at && Roots(*at->cell) == entry.roots) Show(entry.edits);
    ReleaseCollision(id, entry, at);
}

bool OwnerLoaded(const std::string& owner)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    return data && (data->LookupLoadedModByName(owner) || data->LookupLoadedLightModByName(owner));
}

std::vector<std::byte> ModelBytes(const char* model)
{
    const auto path = std::string(_strnicmp(model, "meshes", 6) == 0 ? "" : "Meshes\\") + model;
    std::vector<std::byte> bytes;
    if (!files::Size(path.c_str())) return bytes;
    RE::BSResourceNiBinaryStream stream(path.c_str());
    if (!stream) return bytes;
    std::array<std::byte, 65536> chunk;
    while (const auto got = stream.DoRead(chunk.data(), chunk.size())) bytes.insert(bytes.end(), chunk.data(), chunk.data() + got);
    return bytes;
}

// What the search looks for: an old version by its model's own shapes, since its bounds can hold other objects.
std::optional<Look> LookOf(RE::TESFormID id, const Subject& at, Entry& entry)
{
    if (!entry.baked) return Look{BoundsOf(*at.base), {}, false, true};
    if (!entry.shapes) {
        const auto* model = fallout_cast<const RE::TESModel*>(at.base);
        entry.shapes = model && model->GetModel() ? LitShapes(ModelBytes(model->GetModel())) : std::vector<DrawnShape>{};
        if (entry.shapes->empty()) spdlog::warn("precombined: {:08X}: the model of its old copy cannot be read; the copy stays in sight", id);
    }
    if (entry.shapes->empty()) return {};
    Look look{.shapes = *entry.shapes};
    for (const auto& shape : look.shapes) {
        look.bounds.Add(shape.bounds.min);
        look.bounds.Add(shape.bounds.max);
    }
    return look;
}

// Once a frame, while anything is hidden: what its cell brings back is hidden again.
void Upkeep()
{
    static std::uint32_t frame = 0;
    ++frame;
    for (auto& [id, entry] : hidden) {
        // Whole load orders of old copies: each is looked at a few times a second.
        if (entry.baked && !entry.search && (id + frame) % 16) continue;
        const auto at = SubjectOf(id, entry);
        if (!at || !at->cell->IsAttached()) {
            CloseView(id, entry);
            continue;
        }
        auto* cell = at->cell;
        const bool open = !entry.baked || Gone(id, *entry.baked);
        if (open && cell->loadedData && cell->loadedData->combinedObjectsAttached.load_unchecked()) HoldCollision(id, *at, entry);
        if (!open && entry.open) {
            CloseView(id, entry);
            ReleaseCollision(id, entry, at);
        }
        entry.open = open;
        auto roots = Roots(*cell);
        if (roots != entry.roots) {
            CloseView(id, entry);
            if (!Ready(*cell)) continue;
            entry.edits.clear();
            entry.roots = std::move(roots);
            entry.search.reset();
            if (auto look = LookOf(id, *at, entry)) entry.search.emplace(*cell, at->place, std::move(*look));
            continue;
        }
        if (entry.search) {
            if (!entry.search->Done()) continue;
            entry.edits = entry.search->Take();
            entry.search.reset();
            Hide(entry.edits);
            spdlog::info("precombined: {:08X}: {} drawn copies hidden", id, entry.edits.size());
            if (entry.edits.empty()) spdlog::warn("precombined: {:08X}: its drawn copy was not found in the cell's meshes; it stays in sight", id);
        }
        if (open && !entry.revealed && !entry.edits.empty()) {
            if (const auto hole = previs::Opening::ForRemoval(at->place, BoundsOf(*at->base)))
                previs::runtime::Set(&hidden, id, &*hole, 1);
            entry.revealed = true;
        }
    }
}

// --- Moving things behind an opening -----------------------------------------------------------------------------

using SeesBoxFn = std::uint32_t (*)(const void*, const Vec3*, const Vec3*, std::uint32_t, float*);
SeesBoxFn seesBox = nullptr;
std::atomic<std::uint32_t> movingShown{};

// The camera's openings as of now, for the main thread and the game's three jobs.
bool ThroughOpening(const Vec3& min, const Vec3& max)
{
    using Clock = std::chrono::steady_clock;
    struct View {
        RE::NiTransform camera;
        Clock::time_point made{};
        std::vector<previs::Cone> cones;
    };
    thread_local View view;
    auto* camera = RE::Main::WorldRootCamera();
    if (!camera) return false;
    const auto now = Clock::now();
    if (std::memcmp(&view.camera, &camera->world, sizeof(RE::NiTransform)) != 0 || now - view.made > std::chrono::milliseconds(50)) {
        view.camera = camera->world;
        view.made = now;
        previs::runtime::GatherCones(camera, view.cones);
    }
    if (view.cones.empty()) return false;
    const Vec3 centre = (min + max) * 0.5F, relative = centre - ToVec(view.camera.translate);
    const float radius = (max - min).Length() / 2;
    return std::ranges::any_of(view.cones, [&](const previs::Cone& c) { return c.Meets(relative, radius); }) &&
        camera->PointInFrustum({centre.x, centre.y, centre.z}, radius);
}

// The game tests the box of everything that moves against the depth of the baked walls, also of one that is gone.
std::uint32_t SeesBox(const void* picture, const Vec3* min, const Vec3* max, std::uint32_t flags, float* share)
{
    const auto seen = seesBox(picture, min, max, flags, share);
    if (seen || !previs::runtime::active.load(std::memory_order_relaxed) || !internal::movingThings.load(std::memory_order_relaxed) ||
        !ThroughOpening(*min, *max))
        return seen;
    movingShown.fetch_add(1, std::memory_order_relaxed);
    return 1;
}

void InstallMovingThings()
{
    // The same on 1.10.163, 1.10.984, 1.11.221 and 1.11.240.
    constexpr std::array<std::uint8_t, 18> expected{0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC};
    const REL::Relocation<std::uintptr_t> target{ids::SunShadowCasters::SeesBox};
    if (fusionfixes::VerifiedRuntime("people behind openings") && fusionfixes::VerifySite("people behind openings", target.address(), expected))
        hooks::Install({target.address(), reinterpret_cast<void*>(&SeesBox), reinterpret_cast<void**>(&seesBox)}, "people behind openings");
}

void Tick(RE::PlayerCharacter*, float delta)
{
    internal::UpdateMeshes();
    sinceDrop += delta;
    if (sinceDrop > 0.2F) {
        sinceDrop = 0;
        DropUnusedMasks();
    }
    Upkeep();
}
}

bool Combined(const RE::TESObjectREFR& ref)
{
    static REL::Relocation<bool (*)(const RE::TESObjectCELL*, const RE::TESObjectREFR*)> combined{ids::Precombined::IsCombinedObjectRef};
    const auto* cell = ref.GetParentCell();
    return cell && combined(cell, &ref);
}

bool Hide(RE::TESObjectREFR& ref, std::string_view owner)
{
    const auto id = ref.GetFormID();
    auto* cell = ref.GetParentCell();
    if (Hidden(id)) return true;
    if (!cell || !cell->IsAttached() || !ref.GetObjectReference() || !Combined(ref)) return false;
    Entry entry;
    entry.owner = owner;
    const Subject at{cell, ref.GetObjectReference(), PlaceOf(ref)};
    if (!HoldCollision(id, at, entry)) {
        spdlog::info("precombined: {:08X}: no collision of its own found in its cell's; not hidden", id);
        ReleaseCollision(id, entry, at);
        return false;
    }
    hidden.emplace(id, std::move(entry));
    internal::Wake();
    Upkeep();
    return true;
}

void Show(RE::TESFormID ref)
{
    const auto found = hidden.find(ref);
    if (found == hidden.end()) return;
    if (found->second.baked) {
        found->second.owner.clear();
        return;
    }
    Unhide(ref, found->second);
    hidden.erase(found);
}

bool Hidden(RE::TESFormID ref)
{
    const auto found = hidden.find(ref);
    return found != hidden.end() && !found->second.baked;
}

std::optional<Merged> MergedOf(const RE::TESObjectCELL& cell)
{
    auto* loaded = cell.loadedData;
    auto* node = loaded ? loaded->combinedStaticCollision.get() : nullptr;
    if (!node) return std::nullopt;
    for (auto* object : ObjectsUnder(node)) {
        const auto* body = object->GetBody();
        if (!body || !body->m_shape || !object->sceneObject) continue;
        const auto* mask = MaskOf(node);
        const auto* mesh = mask && body->m_shape == mask->shape ? mask->shape->core : body->m_shape;
        if (mesh->GetType() != RE::hknpShapeType::Enum::kCompressedMesh) continue;
        return Merged{RE::NiPointer<RE::NiAVObject>(node), object, mesh, ToVec(object->sceneObject->world.translate)};
    }
    return std::nullopt;
}

bool SetPassable(const RE::TESObjectCELL& cell, std::span<const std::uint32_t> keys, bool passable)
{
    const auto merged = MergedOf(cell);
    if (!merged) return false;
    if (!passable && !MaskOf(merged->node.get())) return true;
    auto* mask = PutOn(cell, *merged);
    if (!mask) return false;
    internal::Wake();
    for (const auto key : keys) {
        if (passable) mask->open.insert(key);
        else mask->open.erase(key);
    }
    const WriteLock lock(*mask->world->m_worldNP.get());
    Commit(*mask, keys);
    return true;
}

bool SetBodyPassable(const RE::TESObjectCELL& cell, const Place& place, const Aabb& around, bool passable)
{
    constexpr float kSamePlace = 1.0F, kSlack = 12.0F;
    RE::bhkNPCollisionObject* best = nullptr;
    float closest = std::numeric_limits<float>::max();
    auto* world = cell.GetbhkWorld();
    auto* np = world ? world->m_worldNP.get() : nullptr;
    if (!cell.loadedData || !np) return false;
    for (const auto& root : cell.loadedData->preCombined) {
        for (auto* object : ObjectsUnder(root.get())) {
            const auto* node = object->sceneObject;
            const auto* body = object->GetBody();
            if (!node || !body || !body->m_shape || (ToVec(node->world.translate) - place.origin).Length() > kSamePlace) continue;
            // The body's box: its shape's own frame turned into the world.
            const auto& b = np->m_bodyManager.m_bodies[body->m_id.m_value];
            const auto* f = reinterpret_cast<const float*>(&b.m_transform);
            const Place at{Vec3{f[12], f[13], f[14]} * kHavokToGame, {{f[0], f[1], f[2]}, {f[4], f[5], f[6]}, {f[8], f[9], f[10]}}, 1};
            RE::hkTransformf still{};
            auto* t = reinterpret_cast<float*>(&still);
            t[0] = t[5] = t[10] = t[15] = 1.0F;
            RE::hkAabb box{};
            b.m_shape->CalcAabb(still, box);
            // Different things can stand on the same spot (a post and its panel): the one whose size fits.
            const auto its = at.Around({Vec3{box.min.x, box.min.y, box.min.z} * kHavokToGame, Vec3{box.max.x, box.max.y, box.max.z} * kHavokToGame});
            if (!around.Grown(kSlack).Holds(its.min) || !around.Grown(kSlack).Holds(its.max)) continue;
            const float off = (its.min - around.min).Length() + (its.max - around.max).Length();
            if (off < closest) {
                closest = off;
                best = object;
            }
        }
    }
    if (!best) return false;
    RE::CFilter filter;
    filter.filter = best->GetBody()->m_collisionFilterInfo;
    filter.SetNoCollision(passable);
    return best->SetCollisionFilterInfo(filter);
}

namespace internal {
bool RestoreOwned(std::uint32_t ref, const char* owner)
{
    auto it = hidden.find(ref);
    if (!owner || it == hidden.end() || it->second.owner != owner) return false;
    Show(ref);
    return true;
}

void InstallVisibility()
{
    // Older Destructible World DLLs own these hooks. Newer ones acquire the shared service at data ready.
    if (!::GetModuleHandleW(L"B21_DestructibleWorld.dll")) FusionFramework_GetPreVisV1();
    InstallMovingThings();
}

void Report(float delta)
{
    static float since = 0;
    if ((since += delta) < 30) return;
    const float seconds = std::exchange(since, 0.0F);
    const auto moving = movingShown.exchange(0);
    if (const auto stats = previs::runtime::Stats(); stats.active)
        spdlog::info("precombined: {} openings: {} still objects added in {} us a pass, {:.0f} moving boxes shown a second",
            previs::runtime::opened.load(), stats.added, stats.micros, static_cast<float>(moving) / seconds);
}

void SetWideInteriors(bool on) { previs::runtime::wideInteriors = on; }

float OpeningCost() { return CostOfOne(previs::runtime::opened.load(), previs::runtime::micros.load()); }

void HideBaked(const Baked& baked)
{
    const std::scoped_lock guard(bakedLock);
    asked[baked.cell].second.push_back(baked);
    anyAsked = true;
}

void ForgetBaked(std::uint32_t cell)
{
    const std::scoped_lock guard(bakedLock);
    asked[cell] = {true, {}};
    anyAsked = true;
}

void TakeBaked()
{
    if (!anyAsked.load(std::memory_order_relaxed)) return;
    const std::scoped_lock guard(bakedLock);
    anyAsked = false;
    for (auto& [cell, wanted] : asked) {
        if (wanted.first) {
            std::erase_if(hidden, [&](auto& item) {
                auto& [id, entry] = item;
                if (!entry.baked || entry.baked->cell != cell) return false;
                Unhide(id, entry);
                if (entry.owner.empty()) return true;
                entry = Entry{.owner = std::move(entry.owner)};
                return false;
            });
        }
        for (const auto& baked : wanted.second) {
            // One the player's save hides already keeps its owner.
            if (const auto [at, added] = hidden.try_emplace(baked.ref); added) at->second.baked = baked;
        }
        if (!wanted.second.empty()) Wake();
    }
    asked.clear();
}

void OpenViews(std::vector<previs::Cone>& cones)
{
    cones.clear();
    if (!previs::runtime::active.load()) return;
    if (auto* camera = RE::Main::WorldRootCamera()) previs::runtime::GatherCones(camera, cones);
}

void Wake()
{
    if (std::exchange(awake, true)) return;
    player::OnUpdate(0, &Tick);
}

void Save(const F4SE::SerializationInterface* serial)
{
    if (std::ranges::all_of(hidden, [](const auto& item) { return item.second.owner.empty(); }) || !serial->OpenRecord(kRecord, 1)) return;
    for (const auto& [ref, entry] : hidden) {
        if (entry.owner.empty()) continue;
        const auto length = static_cast<std::uint16_t>(entry.owner.size());
        serial->WriteRecordData(ref);
        serial->WriteRecordData(length);
        serial->WriteRecordData(entry.owner.data(), length);
    }
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    if (version != 1) return true;
    std::size_t dropped = 0;
    for (std::uint32_t read = 0; read + 6 <= length;) {
        std::uint32_t ref = 0;
        std::uint16_t size = 0;
        if (serial->ReadRecordData(ref) != 4 || serial->ReadRecordData(size) != 2) break;
        std::string owner(size, '\0');
        if (serial->ReadRecordData(owner.data(), size) != size) break;
        read += 6 + size;
        // A mod taken out of the load order leaves its references as the game has them.
        const auto id = serial->ResolveFormID(ref);
        if (!id || !OwnerLoaded(owner)) {
            ++dropped;
            continue;
        }
        // An object that left the merged scenery since is an ordinary one now. The save keeps its owner for when it is back.
        hidden[*id].owner = std::move(owner);
    }
    spdlog::info("precombined: {} hidden references in this save ({} dropped)", hidden.size(), dropped);
    if (!hidden.empty()) Wake();
    return true;
}

void Revert()
{
    std::erase_if(hidden, [](auto& item) {
        auto& [id, entry] = item;
        if (entry.baked) {
            entry.owner.clear();
            return false;
        }
        Unhide(id, entry);
        return true;
    });
}
}
}
