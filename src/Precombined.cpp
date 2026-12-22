#include "fusionframework/PrecombinedParts.h"

#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/precombined/MeshIndex.h"
#include "fusionframework/precombined/PreVisRuntime.h"

#include "GameIDs.h"
#include "PrecombinedInternal.h"

#include <F4SE/Interfaces.h>
#include <spdlog/spdlog.h>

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
};
// Never destroyed: at exit the engine is already gone.
auto& hidden = *new std::unordered_map<RE::TESFormID, Entry>;
bool awake = false;
float sinceDrop = 0;

Place PlaceOf(const RE::TESObjectREFR& ref)
{
    return {ToVec(ref.data.location), RefRotation(ToVec(ref.data.angle)), ref.refScale ? static_cast<float>(ref.refScale) / 100.0F : 1.0F};
}

Aabb BoundsOf(const RE::TESObjectREFR& ref)
{
    const auto* base = ref.GetObjectReference();
    const auto& b = base->boundData;
    return {{static_cast<float>(b.boundMin.x), static_cast<float>(b.boundMin.y), static_cast<float>(b.boundMin.z)},
        {static_cast<float>(b.boundMax.x), static_cast<float>(b.boundMax.y), static_cast<float>(b.boundMax.z)}};
}

// Holds the reference's triangles open in the cell's mask, if they are not already. False when it has none there.
bool HoldCollision(RE::TESObjectREFR& ref, const RE::TESObjectCELL& cell, Entry& entry)
{
    const auto id = ref.GetFormID();
    const auto merged = MergedOf(cell);
    if (merged && !entry.keys) {
        const Aabb bounds = BoundsOf(ref);
        entry.keys = MeshIndex(merged->mesh, merged->origin).Inside(PlaceOf(ref), std::span(&bounds, 1), kCollisionSlack);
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
    const auto place = PlaceOf(ref);
    entry.body = SetBodyPassable(cell, place, place.Around(BoundsOf(ref)), true);
    entry.bodyRoots = std::move(roots);
    return entry.body;
}

void ReleaseCollision(RE::TESFormID id, Entry& entry, const RE::TESObjectCELL* cell)
{
    for (auto& mask : masks) {
        if (!entry.keys || !std::ranges::contains(mask.holders, id)) continue;
        std::erase(mask.holders, id);
        for (const auto key : *entry.keys)
            if (const auto held = mask.held.find(key); held != mask.held.end() && --held->second == 0) mask.held.erase(held);
        const WriteLock lock(*mask.world->m_worldNP.get());
        Commit(mask, *entry.keys);
    }
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
    if (entry.body && cell && ref && Roots(*cell) == entry.bodyRoots) {
        const auto place = PlaceOf(*ref);
        SetBodyPassable(*cell, place, place.Around(BoundsOf(*ref)), false);
    }
}

void CloseView(RE::TESFormID id, Entry& entry)
{
    if (std::exchange(entry.revealed, false)) previs::runtime::Set(&hidden, id, nullptr, 0);
}

void Unhide(RE::TESFormID id, Entry& entry)
{
    CloseView(id, entry);
    auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
    const auto* cell = ref ? ref->GetParentCell() : nullptr;
    if (cell && Roots(*cell) == entry.roots) Show(entry.edits);
    ReleaseCollision(id, entry, cell);
}

bool OwnerLoaded(const std::string& owner)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    return data && (data->LookupLoadedModByName(owner) || data->LookupLoadedLightModByName(owner));
}

// Once a frame, while anything is hidden: what its cell brings back is hidden again.
void Upkeep()
{
    for (auto& [id, entry] : hidden) {
        auto* ref = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
        auto* cell = ref ? ref->GetParentCell() : nullptr;
        if (!cell || !cell->IsAttached() || !ref->GetObjectReference()) {
            CloseView(id, entry);
            continue;
        }
        if (cell->loadedData && cell->loadedData->combinedObjectsAttached.load_unchecked()) HoldCollision(*ref, *cell, entry);
        auto roots = Roots(*cell);
        if (roots != entry.roots) {
            CloseView(id, entry);
            if (!Ready(*cell)) continue;
            entry.edits.clear();
            entry.roots = std::move(roots);
            entry.search.emplace(*cell, PlaceOf(*ref), Look{BoundsOf(*ref), {}, false, true});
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
        if (!entry.revealed && !entry.edits.empty()) {
            if (const auto hole = previs::Opening::ForRemoval(PlaceOf(*ref), BoundsOf(*ref)))
                previs::runtime::Set(&hidden, id, &*hole, 1);
            entry.revealed = true;
        }
    }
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
    if (hidden.contains(id)) return true;
    if (!cell || !cell->IsAttached() || !ref.GetObjectReference() || !Combined(ref)) return false;
    Entry entry;
    entry.owner = owner;
    if (!HoldCollision(ref, *cell, entry)) {
        spdlog::info("precombined: {:08X}: no collision of its own found in its cell's; not hidden", id);
        ReleaseCollision(id, entry, cell);
        return false;
    }
    hidden.emplace(id, std::move(entry));
    internal::Wake();
    Upkeep();
    return true;
}

void Show(RE::TESFormID ref)
{
    if (const auto found = hidden.find(ref); found != hidden.end()) {
        Unhide(ref, found->second);
        hidden.erase(found);
    }
}

bool Hidden(RE::TESFormID ref) { return hidden.contains(ref); }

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
}

void Wake()
{
    if (std::exchange(awake, true)) return;
    player::OnUpdate(0, &Tick);
}

void Save(const F4SE::SerializationInterface* serial)
{
    if (hidden.empty() || !serial->OpenRecord(kRecord, 1)) return;
    for (const auto& [ref, entry] : hidden) {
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
        hidden[*id].owner = std::move(owner);
    }
    spdlog::info("precombined: {} hidden references in this save ({} dropped)", hidden.size(), dropped);
    if (!hidden.empty()) Wake();
    return true;
}

void Revert()
{
    for (auto& [id, entry] : hidden) Unhide(id, entry);
    hidden.clear();
}
}
}
