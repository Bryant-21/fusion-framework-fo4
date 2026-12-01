#include "fusionframework/Game.h"

#include "CollisionMarkerOverlap.h"
#include "CollisionMarkerOverlapRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

namespace fusionfixes::markeroverlap {
    namespace {
        // TESObjectREFR::InitHavokForCollisionObject builds every CollisionMarker as a solid body in system group 3, and
        // bhkCollisionFilter::IsCollisionEnabled never lets two bodies of one system group collide. FO76 stands actors
        // inside markers that block actors (each anti-air turret in an L_ACTORZONE sphere) and leaves them there; FO4
        // shoves them out. A marker the actor stands in when either loads takes the actor's system group: it stops
        // pushing that actor and still blocks everyone else. docs/fixes/collision-marker-overlap.md
        constexpr std::uint32_t kCollisionMarker = 0x21;
        // shortcut: markers centred farther than this from the actor are not checked; raise it if a bigger marker shows up.
        constexpr float kSearchRadius = 2048.0F;

        constexpr std::array<std::uint8_t, 9> kRefrEntryOg{ 0x40, 0x53, 0x48, 0x81, 0xEC, 0xD0, 0x00, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 9> kRefrEntryAe{ 0x40, 0x55, 0x56, 0x48, 0x8D, 0x6C, 0x24, 0xB1, 0x48 };
        constexpr std::array<std::uint8_t, 12> kActorEntryOg{ 0x40, 0x55, 0x57, 0x41, 0x56, 0x48, 0x8D, 0xAC, 0x24, 0x50, 0xFC, 0xFF };
        constexpr std::array<std::uint8_t, 12> kActorEntryAe{ 0x40, 0x55, 0x56, 0x57, 0x48, 0x8D, 0xAC, 0x24, 0x90, 0xFC, 0xFF, 0xFF };

        using InitHavok_t = void (*)(RE::TESObjectREFR*);
        InitHavok_t g_refrInitHavok = nullptr;
        InitHavok_t g_actorInitHavok = nullptr;

        struct MarkerBody {
            RE::bhkNPCollisionObject* object = nullptr;
            Marker shape;
        };

        bool Find(RE::TESObjectREFR* a_ref, MarkerBody& a_out)
        {
            const auto* base = a_ref ? a_ref->GetObjectReference() : nullptr;
            if (!base || base->GetFormID() != kCollisionMarker || !a_ref->extraList)
                return false;
            const auto* primitive = a_ref->extraList->GetPrimitive();
            auto* node = a_ref->Get3D();
            auto* object = node && node->collisionObject ? node->collisionObject->IsbhkNPCollisionObject() : nullptr;
            const auto type = primitive ? static_cast<std::uint32_t>(primitive->type.underlying()) : 0u;
            if (!object || !object->GetBody() || !HasBody(type))
                return false;
            const auto& world = node->world;
            a_out.object = object;
            a_out.shape.type = type;
            a_out.shape.radii = { primitive->radii.x, primitive->radii.y, primitive->radii.z };
            a_out.shape.center = { world.translate.x, world.translate.y, world.translate.z };
            for (int row = 0; row < 3; ++row) {
                a_out.shape.rotate[row][0] = world.rotate.entry[row].x;
                a_out.shape.rotate[row][1] = world.rotate.entry[row].y;
                a_out.shape.rotate[row][2] = world.rotate.entry[row].z;
            }
            return true;
        }

        Standing Capsule(RE::Actor& a_actor)
        {
            const auto position = a_actor.GetPosition();
            const auto low = a_actor.GetBoundMin();
            const auto high = a_actor.GetBoundMax();
            return FromBounds({ position.x, position.y, position.z }, { low.x, low.y, low.z }, { high.x, high.y, high.z });
        }

        // Both refs are in loaded cells; the actor's own cell may still be attaching, so it is walked directly too.
        template <class F>
        void ForEachNearby(RE::TESObjectREFR& a_ref, F&& a_visit)
        {
            auto* cell = a_ref.parentCell;
            if (!cell)
                return;
            const auto position = a_ref.GetPosition();
            const auto visit = [&](RE::TESObjectREFR* a_other) {
                return a_other && a_other != &a_ref ? a_visit(*a_other) : RE::BSContainer::ForEachResult::kContinue;
            };
            cell->ForEachReferenceInRange(position, kSearchRadius, visit);
            if (cell->IsExterior())
                if (auto* tes = RE::TES::GetSingleton())
                    tes->ForEachReferenceInRange(position, kSearchRadius, visit);
        }

        bool SetGroup(RE::TESObjectREFR& a_owner, RE::bhkNPCollisionObject& a_object, std::uint32_t a_group)
        {
            RE::CFilter filter{ a_object.GetBody()->m_collisionFilterInfo };
            if (!a_group || filter.GetSystemGroup() == a_group)
                return false;
            filter.SetSystemGroup(a_group);
            using Lock_t = void (*)(RE::hknpBSWorld*);
            static REL::Relocation<Lock_t> mark{ fusionframework::ids::AnimationBridge::MarkForWrite };
            static REL::Relocation<Lock_t> unmark{ fusionframework::ids::AnimationBridge::UnmarkForWrite };
            auto* world = a_owner.parentCell ? a_owner.parentCell->GetbhkWorld() : nullptr;
            auto* physics = world ? world->m_worldNP.get() : nullptr;
            if (physics)
                mark(physics);
            const bool changed = a_object.SetCollisionFilterInfo(filter);
            if (physics)
                unmark(physics);
            return changed;
        }

        // One system group per marker: a marker two actors stand in keeps blocking the one paired first.
        bool Pair(RE::TESObjectREFR& a_marker, const MarkerBody& a_body, RE::Actor& a_actor)
        {
            const bool changed = SetGroup(a_marker, *a_body.object, a_actor.GetCollisionFilter().GetSystemGroup());
            if (changed)
                spdlog::info("collision marker overlap: marker {:08X} lets {:08X} stay inside it", a_marker.GetFormID(), a_actor.GetFormID());
            return changed;
        }

        bool IsNonPlayerActor(RE::TESObjectREFR& a_ref)
        {
            return a_ref.GetFormType() == RE::ENUM_FORM_ID::kACHR && &a_ref != RE::PlayerCharacter::GetSingleton() && a_ref.Get3D();
        }

        // An actor standing on a marker keeps it as its floor. What fills its own column above that floor (the Guardian's gun
        // base, guardianbotbase.nif x3, around the robot's lower half) takes the actor's system group instead: FO4 otherwise
        // lifts the controller onto the base's top and off to its side. Rays straight down the column find it, so a room whose
        // bound box merely contains the actor is never touched.
        constexpr float kFloorTolerance = 8.0F;
        constexpr int kColumnHits = 16;  // surfaces one ray passes on its way down
        constexpr std::size_t kFloorActors = 64;
        std::mutex g_floorLock;
        std::vector<std::uint32_t> g_floorActors;  // shortcut: never pruned, ids of unloaded actors are skipped; raise the cap if it fills
        std::atomic<bool> g_anyFloorActor{ false };

        bool IsPrimitive(RE::TESObjectREFR& a_ref)
        {
            return a_ref.extraList && a_ref.extraList->GetPrimitive();
        }

        bool BlocksActors(RE::COL_LAYER a_layer)
        {
            return a_layer == RE::COL_LAYER::kStatic || a_layer == RE::COL_LAYER::kAnimStatic;
        }

        void ForEachCollisionObject(RE::NiAVObject& a_3d, const std::function<void(RE::bhkNPCollisionObject&)>& a_visit)
        {
            if (auto* object = a_3d.collisionObject ? a_3d.collisionObject->IsbhkNPCollisionObject() : nullptr; object && object->GetBody())
                a_visit(*object);
            if (auto* node = a_3d.IsNode())
                for (auto& child : node->children)
                    if (child)
                        ForEachCollisionObject(*child, a_visit);
        }

        void PairColumn(RE::TESObjectREFR& a_ref, RE::Actor& a_actor)
        {
            auto* root = a_ref.Get3D();
            if (!root)
                return;
            const auto group = a_actor.GetCollisionFilter().GetSystemGroup();
            int paired = 0;
            ForEachCollisionObject(*root, [&](RE::bhkNPCollisionObject& a_object) {
                if (BlocksActors(RE::CFilter{ a_object.GetBody()->m_collisionFilterInfo }.GetCollisionLayer()) && SetGroup(a_ref, a_object, group))
                    ++paired;
            });
            if (paired)
                spdlog::info("collision marker overlap: {:08X} fills the column of {:08X}, which stands on a marker; {} of its bodies stop "
                             "pushing it", a_ref.GetFormID(), a_actor.GetFormID(), paired);
        }

        // Each ray walks down from the top of the actor to just above its floor, one surface at a time.
        void ClaimColumn(RE::Actor& a_actor)
        {
            auto* cell = a_actor.parentCell;
            if (!cell || !cell->IsAttached() || !cell->GetbhkWorld())
                return;
            const auto feet = a_actor.GetPosition();
            const auto standing = Capsule(a_actor);
            const float scale = static_cast<float>(a_actor.refScale) / 100.0F;
            const float top = feet.z + std::max(standing.height * scale, 128.0F);
            const float bottom = feet.z + kFloorTolerance;
            const float spread = standing.radius * scale * 0.5F;
            const std::array<std::pair<float, float>, 5> offsets{ { { 0.0F, 0.0F }, { spread, 0.0F }, { -spread, 0.0F }, { 0.0F, spread }, { 0.0F, -spread } } };
            for (const auto& [dx, dy] : offsets) {
                float from = top;
                for (int hit = 0; hit < kColumnHits && from > bottom; ++hit) {
                    RE::bhkPickData pick;
                    pick.SetStartEnd({ feet.x + dx, feet.y + dy, from }, { feet.x + dx, feet.y + dy, bottom });
                    pick.allowFailedPicks = false;
                    pick.customCollideLayers = (1ULL << std::to_underlying(RE::COL_LAYER::kStatic)) |
                                               (1ULL << std::to_underlying(RE::COL_LAYER::kAnimStatic));
                    // The fraction comes off Pick's result, never GetHitFraction (it faults); see Bridge.cpp HeightAboveGround.
                    auto* object = cell->Pick(pick);
                    const float length = pick.castQuery.m_ray.m_direction.w;
                    if (pick.pickFailed || !pick.result.hitResult.val() || !object || !std::isfinite(length) || length <= 0.0F)
                        break;
                    const float fraction = pick.result.fraction.val() / length;
                    if (!std::isfinite(fraction) || fraction < 0.0F || fraction > 1.0F)
                        break;
                    auto* owner = RE::TESObjectREFR::FindReferenceFor3D(object);
                    if (owner && owner != &a_actor && owner->GetFormType() != RE::ENUM_FORM_ID::kACHR && !IsPrimitive(*owner))
                        PairColumn(*owner, a_actor);
                    from -= (from - bottom) * fraction + 0.5F;
                }
            }
        }

        void StandOnFloor(RE::TESObjectREFR& a_marker, RE::Actor& a_actor)
        {
            const auto id = a_actor.GetFormID();
            {
                std::scoped_lock lock(g_floorLock);
                if (std::ranges::find(g_floorActors, id) == g_floorActors.end() && g_floorActors.size() < kFloorActors)
                    g_floorActors.push_back(id);
                g_anyFloorActor = true;
            }
            spdlog::info("collision marker overlap: {:08X} stands on marker {:08X}, which stays its floor", id, a_marker.GetFormID());
            ClaimColumn(a_actor);
        }

        Placed PlacedOf(RE::TESObjectREFR& a_ref, const RE::NiAVObject& a_3d)
        {
            const auto low = a_ref.GetBoundMin();
            const auto high = a_ref.GetBoundMax();
            const auto& world = a_3d.world;
            Placed placed{ { low.x, low.y, low.z }, { high.x, high.y, high.z }, { world.translate.x, world.translate.y, world.translate.z } };
            for (int row = 0; row < 3; ++row) {
                placed.rotate[row][0] = world.rotate.entry[row].x;
                placed.rotate[row][1] = world.rotate.entry[row].y;
                placed.rotate[row][2] = world.rotate.entry[row].z;
            }
            placed.scale = world.scale;
            return placed;
        }

        // A static that loads after the actor standing in it: look down that actor's column again.
        void ClaimForFloorActors(RE::TESObjectREFR& a_ref)
        {
            if (!g_anyFloorActor.load(std::memory_order_relaxed) || a_ref.GetFormType() == RE::ENUM_FORM_ID::kACHR || IsPrimitive(a_ref))
                return;
            auto* root = a_ref.Get3D();
            if (!root)
                return;
            std::vector<std::uint32_t> actors;
            {
                std::scoped_lock lock(g_floorLock);
                actors = g_floorActors;
            }
            const auto placed = PlacedOf(a_ref, *root);
            for (const auto id : actors) {
                auto* actor = RE::TESForm::GetFormByID<RE::Actor>(id);
                if (!actor || !actor->Get3D())
                    continue;
                const auto feet = actor->GetPosition();
                if (Encloses(placed, { feet.x, feet.y, feet.z + kFloorTolerance }))
                    ClaimColumn(*actor);
            }
        }

        void RefrInitHavok(RE::TESObjectREFR* a_ref)
        {
            g_refrInitHavok(a_ref);
            MarkerBody body;
            if (!Find(a_ref, body)) {
                if (a_ref)
                    ClaimForFloorActors(*a_ref);
                return;
            }
            ForEachNearby(*a_ref, [&](RE::TESObjectREFR& a_other) {
                if (!IsNonPlayerActor(a_other))
                    return RE::BSContainer::ForEachResult::kContinue;
                auto& actor = static_cast<RE::Actor&>(a_other);
                const auto standing = Capsule(actor);
                if (StandsOn(body.shape, standing.base, kFloorTolerance)) {
                    StandOnFloor(*a_ref, actor);
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                return Overlaps(body.shape, standing) && Pair(*a_ref, body, actor) ? RE::BSContainer::ForEachResult::kStop
                                                                                   : RE::BSContainer::ForEachResult::kContinue;
            });
        }

        void ActorInitHavok(RE::TESObjectREFR* a_ref)
        {
            g_actorInitHavok(a_ref);
            if (!a_ref || !IsNonPlayerActor(*a_ref))
                return;
            auto& actor = static_cast<RE::Actor&>(*a_ref);
            const auto standing = Capsule(actor);
            RE::TESObjectREFR* floor = nullptr;
            ForEachNearby(actor, [&](RE::TESObjectREFR& a_other) {
                MarkerBody body;
                if (Find(&a_other, body)) {
                    if (StandsOn(body.shape, standing.base, kFloorTolerance))
                        floor = &a_other;
                    else if (Overlaps(body.shape, standing))
                        Pair(a_other, body, actor);
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            if (floor)
                StandOnFloor(*floor, actor);
        }
    }

    void Install()
    {
        const auto runtime = VerifiedRuntime("collision marker overlap");
        if (!runtime)
            return;
        namespace ids = fusionframework::ids::CollisionMarkerOverlap;
        const auto refr = REL::Relocation<std::uintptr_t>{ ids::RefrInitHavok }.address();
        const auto actor = REL::Relocation<std::uintptr_t>{ ids::ActorInitHavok }.address();
        if (!VerifySite("collision marker overlap", refr, *runtime ? kRefrEntryOg : kRefrEntryAe) ||
            !VerifySite("collision marker overlap", actor, *runtime ? kActorEntryOg : kActorEntryAe))
            return;
        const std::array hooks{
            fusionframework::hooks::Hook{ refr, reinterpret_cast<void*>(&RefrInitHavok), reinterpret_cast<void**>(&g_refrInitHavok) },
            fusionframework::hooks::Hook{ actor, reinterpret_cast<void*>(&ActorInitHavok), reinterpret_cast<void**>(&g_actorInitHavok) },
        };
        if (!fusionframework::hooks::Install(hooks, "collision marker overlap"))
            return;
        spdlog::info("collision marker overlap installed: actors loaded inside a collision marker are not pushed out of it");
    }
}
