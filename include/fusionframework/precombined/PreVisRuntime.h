#pragma once
// One implementation for the Framework service and the fallback in plugins supporting older DLLs.
// Include from one translation unit. Only the module owning the camera hooks calls Install.
#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/precombined/PreVis.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <optional>
#include <functional>
#include <map>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>
#include <xmmintrin.h>

namespace fusionframework::precombined::previs::runtime {
namespace {
RE::NiPoint3 ToNi(Vec3 v) { return {v.x, v.y, v.z}; }
Vec3 ToVec(const RE::NiPoint3& v) { return {v.x, v.y, v.z}; }

using Group = RE::BSCullingGroup;
using GroupFn = void (*)(Group*, Group*);
GroupFn original = nullptr;
using RegisterFn = void (*)(unsigned, RE::NiAVObject*);
RegisterFn update = nullptr;
std::mutex mapLock;
auto& objects = *new std::unordered_map<unsigned, RE::NiAVObject*>;
std::uint64_t objectRevision = 0;
std::mutex lock;
using Clock = std::chrono::steady_clock;
Clock::time_point changed{};
struct Tracked {
    Opening hole;
    Vec3 eye{};
    Clock::time_point checked{};
    float depth = kUnbounded;
    std::vector<Vec3> offscreenGaps{};

    bool Current(RE::NiCamera& camera, Vec3 position, Clock::time_point now) const
    {
        if (checked <= changed || now - checked >= std::chrono::milliseconds(150) || (position - eye).Length() >= 1) return false;
        // Turning or zooming can expose a gap before the usual refresh.
        return std::ranges::none_of(offscreenGaps, [&](Vec3 ray) {
            return camera.PointInFrustum(ToNi(position + ray), 0);
        });
    }
};
using Key = std::pair<const void*, std::uint64_t>;
std::map<Key, std::vector<Tracked>> openings;
std::atomic<bool> active{};
std::atomic<unsigned> added{}, micros{}, limited{}, probeMicros{}, opened{};

// The engine numbers a cell's merged shapes with 14 bits, so in an interior with more of them a later shape takes the
// number of an earlier one. The visibility file numbers them on. Here the later one gets its own number.
constexpr unsigned kShapeNumbers = 0x4000, kInteriorShapes = 0xFD000000;
std::atomic<bool> wideInteriors{};
auto& widened = *new std::unordered_map<unsigned, unsigned>;  // under mapLock: engine number, how many more share it

std::optional<unsigned> Widen(unsigned id, RE::NiAVObject* object)
{
    const auto* tes = RE::TES::GetSingleton();
    const auto number = id - kInteriorShapes;
    if (!object || number >= kShapeNumbers || !wideInteriors.load() || !tes || !tes->interiorCell || !tes->interiorCell->loadedData) return {};
    const auto& shapes = tes->interiorCell->loadedData->preCombined;
    if (shapes.size() <= kShapeNumbers) return {};
    const std::scoped_lock guard(mapLock);
    const auto first = objects.find(id);
    if (first == objects.end() || first->second == object) return {};
    // The outdoor cell left behind can still hold the number.
    if (!std::any_of(shapes.begin() + number, shapes.end(), [&](const auto& shape) { return shape.get() == first->second; })) return {};
    const auto more = widened.find(id);
    const auto next = more == widened.end() ? 1U : more->second + 1;
    if (next * kShapeNumbers > 0xFFFFFF - number) return {};
    widened[id] = next;
    return id + next * kShapeNumbers;
}

void Register(unsigned id, RE::NiAVObject* object)
{
    if (const auto own = Widen(id, object)) id = *own;
    if (!object) {
        unsigned more = 0;
        {
            const std::scoped_lock guard(mapLock);
            if (const auto found = widened.find(id); found != widened.end()) {
                more = found->second;
                widened.erase(found);
            }
        }
        for (; more; --more) Register(id + more * kShapeNumbers, nullptr);
    }
    static REL::Relocation<const RE::Setting*> enabled{RE::ID::BSPreCulledObjects::bUsePreCulledObjects};
    // Addictol keeps the engine table empty. Observe registrations before the owner can release the old node.
    {
        const std::scoped_lock guard(mapLock);
        if (object && enabled->GetBinary()) {
            auto& slot = objects[id];
            if (std::exchange(slot, object) != object) ++objectRevision;
        } else if (objects.erase(id)) ++objectRevision;
    }
    update(id, object);
}

// The openings `camera` can see into. Returns how many of them end at a solid backing.
unsigned GatherCones(RE::NiCamera* camera, std::vector<Cone>& cones)
{
    const auto& view = camera->world;
    const auto eye = ToVec(view.translate);
    const auto& row = view.rotate.entry[0];
    const Vec3 forward{row.x, row.y, row.z};
    cones.clear();
    const auto now = Clock::now();
    unsigned capped = 0;
    {
        const std::scoped_lock guard(lock);
        for (const auto& [_, holes] : openings) {
            for (const auto& entry : holes) {
                const auto& hole = entry.hole;
                auto cone = Cone::Through(eye, forward, hole);
                if (!cone || (!cone->AtOpening() && !camera->PointInFrustum(ToNi(hole.centre), hole.radius))) continue;
                if (std::isfinite(entry.depth) && entry.Current(*camera, eye, now)) {
                    cone->farDepth = entry.depth;
                    ++capped;
                }
                cones.push_back(*cone);
            }
        }
    }
    return capped;
}

unsigned Extra(Group* normal, Group* noShadow)
{
    auto* camera = RE::Main::WorldRootCamera();
    if (!camera) return 0;
    const auto eye = ToVec(camera->world.translate);
    thread_local std::vector<Cone> cones;
    limited = GatherCones(camera, cones);
    if (cones.empty()) return 0;
    const bool inside = std::ranges::any_of(cones, [](const Cone& c) { return c.AtOpening() && !std::isfinite(c.farDepth); });
    static REL::Relocation<RE::BSTArray<std::uint32_t>*> visible{RE::ID::BSPreCulledObjects::PreCulledIDA};
    static REL::Relocation<void (*)(Group*, RE::NiAVObject*, const RE::NiBound&, unsigned)> add{RE::ID::BSCullingGroup::Add};
    if (visible->empty()) return 0;
    thread_local std::vector<unsigned> submitted;
    submitted.clear();
    for (auto id : *visible) submitted.push_back(VisibilityKey(id));
    std::ranges::sort(submitted);
    if (!inside) std::ranges::sort(cones, std::greater{}, &Cone::slope);
    // Adding allocates, and with little memory left the game then unloads a cell, which comes back to Register.
    thread_local std::vector<RE::NiPointer<RE::NiAVObject>> seen;
    std::unique_lock guard(mapLock);
    // Cache registration order only. Bounds, culling flags and the camera can change on every pass.
    thread_local std::vector<std::pair<unsigned, RE::NiAVObject*>> nodes;
    thread_local std::uint64_t revision = 0;
    if (revision != objectRevision) {
        nodes.clear();
        nodes.reserve(objects.size());
        for (const auto& entry : objects) nodes.push_back(entry);
        revision = objectRevision;
    }
    constexpr std::size_t ahead = 16;
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (i + ahead < nodes.size()) {
            const auto* next = nodes[i + ahead].second;
            _mm_prefetch(reinterpret_cast<const char*>(&next->worldBound), _MM_HINT_T0);
            _mm_prefetch(reinterpret_cast<const char*>(&next->flags), _MM_HINT_T0);
        }
        const auto& [id, obj] = nodes[i];
        if (obj->GetAppCulled()) continue;
        const auto& bound = obj->worldBound;
        if (!RE::NiCamera::BoundInFrustum(bound, camera)) continue;
        const Vec3 delta = ToVec(bound.center) - eye;
        if (!inside && !std::ranges::any_of(cones, [&](const Cone& c) { return c.Meets(delta, bound.fRadius); })) continue;
        if (std::ranges::binary_search(submitted, VisibilityKey(id))) continue;
        seen.emplace_back(obj);
    }
    guard.unlock();
    for (const auto& obj : seen) add(obj->ShadowCaster() ? normal : noShadow, obj.get(), obj->worldBound, 0);
    const auto count = static_cast<unsigned>(seen.size());
    seen.clear();
    return count;
}

void Collect(Group* normal, Group* noShadow)
{
    if (active.load()) {
        const auto start = std::chrono::steady_clock::now();
        added = Extra(normal, noShadow);
        micros = static_cast<unsigned>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count());
    }
    original(normal, noShadow);
}

void Refresh(RE::PlayerCharacter*, float)
{
    if (!active.load()) return;
    auto* camera = RE::Main::WorldRootCamera();
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* cell = player ? player->parentCell : nullptr;
    if (!camera || !cell) return;
    const auto start = Clock::now();
    const auto eye = ToVec(camera->world.translate);
    const auto& row = camera->world.rotate.entry[0];
    const Vec3 forward{row.x, row.y, row.z};
    // One opening per update. Never run Havok queries in the camera callback or under the openings lock.
    Clock::time_point oldest = start;
    Key id{};
    std::size_t index{};
    std::optional<Cone> cone;
    float radius{};
    {
        const std::scoped_lock guard(lock);
        for (const auto& [key, holes] : openings) {
            for (std::size_t i = 0; i < holes.size(); ++i) {
                const auto& entry = holes[i];
                // Leave time for a camera pass between the last update and expiry.
                if (entry.checked >= oldest || entry.Current(*camera, eye, start + std::chrono::milliseconds(30))) continue;
                const auto& hole = entry.hole;
                const auto view = Cone::Through(eye, forward, hole);
                if (!view || (!view->AtOpening() && !camera->PointInFrustum(ToNi(hole.centre), hole.radius))) continue;
                oldest = entry.checked;
                id = key;
                index = i;
                cone = view;
                radius = hole.radius;
            }
        }
    }
    if (!cone) return;
    std::vector<Vec3> offscreenGaps;
    const auto visible = [&](Vec3 ray) {
        if (camera->PointInFrustum(ToNi(eye + ray), 0)) return true;
        offscreenGaps.push_back(ray);
        return false;
    };
    const float depth = cone->BackingDepth(radius, visible, [&](Vec3 from, Vec3 to) -> std::optional<float> {
        const auto layer = [](RE::COL_LAYER l) { return 1ULL << std::to_underlying(l); };
        RE::bhkPickData pick;
        pick.SetStartEnd(ToNi(eye + from), ToNi(eye + to));
        pick.allowFailedPicks = false;
        pick.customCollideLayers = layer(RE::COL_LAYER::kTerrain) | layer(RE::COL_LAYER::kGround) | layer(RE::COL_LAYER::kStatic) | layer(RE::COL_LAYER::kAnimStatic);
        (void)cell->Pick(pick);
        const float length = pick.castQuery.m_ray.m_direction.w;
        if (pick.pickFailed || !pick.result.hitResult.val() || !std::isfinite(length) || length <= 0) return std::nullopt;
        const auto& info = pick.result.hitBodyInfo;
        const float hit = pick.result.fraction.val() / length;
        return hit >= 0 && hit <= 1 && info.shapeCollisionFilterInfo.val().GetCollisionLayer() == RE::COL_LAYER::kStatic &&
            Opaque(info.shapeUserData.val()) ? std::optional{hit} : std::nullopt;
    });
    const std::scoped_lock guard(lock);
    if (changed >= start) return;
    auto& entry = openings.at(id)[index];
    entry.eye = eye;
    entry.depth = depth;
    entry.offscreenGaps = std::move(offscreenGaps);
    entry.checked = start;
    probeMicros = static_cast<unsigned>(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - start).count());
}

void Set(const void* owner, std::uint64_t id, const Opening* holes, std::size_t count)
{
    std::vector<Tracked> entries;
    entries.reserve(count);
    for (std::size_t i = 0; i < count; ++i) entries.push_back({holes[i]});
    const std::scoped_lock guard(lock);
    if (entries.empty()) {
        if (!openings.erase({owner, id})) return;
    } else {
        openings[{owner, id}] = std::move(entries);
    }
    changed = Clock::now();
    opened = static_cast<unsigned>(openings.size());
    active = !openings.empty();
}

void Reset(const void* owner)
{
    const std::scoped_lock guard(lock);
    if (std::erase_if(openings, [owner](const auto& entry) { return entry.first.first == owner; })) changed = Clock::now();
    opened = static_cast<unsigned>(openings.size());
    active = !openings.empty();
}

Metrics Stats() { return {active.load(), added.load(), micros.load(), limited.load(), probeMicros.load()}; }

constexpr Service service{Set, Reset, Stats};

const Service* Install()
{
    static const auto* installed = [] {
        const hooks::Hook hooks[]{
            {RE::ID::BSPreCulledObjects::UpdateIDto3DMap, reinterpret_cast<void*>(&Register), reinterpret_cast<void**>(&update)},
            {RE::ID::BSPreCulledObjects::AddToCullingGroup, reinterpret_cast<void*>(&Collect), reinterpret_cast<void**>(&original)}};
        if (fusionframework::hooks::Install(hooks, "visibility through openings"))
            player::OnUpdate(10, &Refresh);
        else spdlog::error("cannot extend camera visibility through openings");
        return &service;
    }();
    return installed;
}
}
}
