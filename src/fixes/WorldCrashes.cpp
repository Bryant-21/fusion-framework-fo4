#include "fusionframework/Game.h"

#include "WorldCrashes.h"
#include "PatchRuntime.h"
#include "WorldCrashRules.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <atomic>
#include <mutex>
#include <unordered_set>

namespace fusionfixes::worldcrashes {
    namespace {
        namespace ids = fusionframework::ids::WorldCrashes;

        REL::Trampoline g_trampoline{ "FusionFixes_WorldCrashes" };

        constexpr std::uint8_t kNop = 0x90;

        std::uintptr_t Address(const REL::VariantID& a_id)
        {
            return REL::Relocation<std::uintptr_t>{ a_id }.address();
        }

        bool Calls(std::string_view a_feature, std::uintptr_t a_site, std::uintptr_t a_target)
        {
            std::int32_t displacement{};
            std::memcpy(&displacement, reinterpret_cast<const void*>(a_site + 1), sizeof(displacement));
            if (*reinterpret_cast<const std::uint8_t*>(a_site) == 0xE8 && a_site + 5 + displacement == a_target)
                return true;
            spdlog::warn("{} unchanged: {:X} does not hold the expected call", a_feature, a_site);
            return false;
        }

        // Jumps (or calls) to the stub and fills the rest of the replaced instruction.
        void PatchToStub(std::uintptr_t a_site, std::size_t a_size, std::span<const std::uint8_t> a_code, bool a_call)
        {
            auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(a_code.size()));
            std::memcpy(stub, a_code.data(), a_code.size());
            REL::WriteSafeFill(a_site, kNop, a_size);
            if (a_call)
                g_trampoline.write_call<5>(a_site, reinterpret_cast<std::uintptr_t>(stub));
            else
                g_trampoline.write_jmp<5>(a_site, reinterpret_cast<std::uintptr_t>(stub));
        }

        constexpr std::size_t kMaxReports = 100;

        // True once for each object, for the first kMaxReports of them.
        bool FirstReport(const RE::TESObjectREFR* a_reference)
        {
            static std::mutex lock;
            static std::unordered_set<std::uint32_t> reported;
            const std::scoped_lock guard{ lock };
            if (reported.size() >= kMaxReports || !reported.insert(a_reference->GetFormID()).second)
                return false;
            if (reported.size() == kMaxReports)
                spdlog::warn("missing base objects: {} objects so far, more are not listed", kMaxReports);
            return true;
        }

        namespace missingbase {
            // A plugin places an object whose base object does not exist (its master changed, or was edited out). The game keeps
            // that object for the whole session, with no base object, and reads the base without a test in many places. When the
            // plugin only changes an object that an earlier plugin placed well, the earlier base object is still there.
            RE::TESBoundObject* EarlierBase(RE::TESObjectREFR* a_reference, RE::TESFile* a_file, std::uint32_t a_missing)
            {
                auto* earlier = a_reference->data.objectReference;
                if (FirstReport(a_reference)) {
                    const auto plugin = a_file ? a_file->GetFilename() : std::string_view{ "?" };
                    if (earlier)
                        spdlog::warn("missing base object: {} places {:08X} with the base object {:08X}, which does not exist; it keeps the one an earlier plugin gave it, {:08X}",
                            plugin, a_reference->GetFormID(), a_missing, earlier->GetFormID());
                    else
                        spdlog::warn("missing base object: {} places {:08X} with the base object {:08X}, which does not exist; the object cannot appear",
                            plugin, a_reference->GetFormID(), a_missing);
                }
                return earlier;
            }

            void NoBase(const RE::TESObjectREFR* a_reference)
            {
                if (FirstReport(a_reference))
                    spdlog::warn("missing base object: {:08X} has none", a_reference->GetFormID());
            }

            void Install(std::size_t a_runtime)
            {
                const auto store = Address(ids::LoadReference) + ids::kStoreBase[a_runtime];
                if (VerifySite("missing base object", store, kStoreBase)) {
                    PatchToStub(store, kStoreBase.size(), StoreBaseStub(a_runtime == 0 ? 0x77 : 0x40, reinterpret_cast<std::uintptr_t>(&EarlierBase)), true);
                    spdlog::info("missing base object: an object keeps its earlier base object when a later plugin names one that does not exist");
                }
                std::size_t guarded = 0, sites = 0;
                for (const auto& read : ids::kBaseReads) {
                    if (!read.load[a_runtime])
                        continue;
                    ++sites;
                    const auto function = Address(read.function);
                    const auto site = function + read.load[a_runtime];
                    if (!VerifySite("missing base object", site, read.bytes))
                        continue;
                    PatchToStub(site, read.bytes.size(),
                        LoadBaseStub(read.bytes, reinterpret_cast<std::uintptr_t>(&NoBase), site + read.bytes.size(), function + read.skip[a_runtime]), false);
                    ++guarded;
                }
                spdlog::info("missing base object: {} of {} reads guarded", guarded, sites);
            }
        }

        namespace playergrid {
            using IsPointInCell_t = bool (*)(RE::TESObjectCELL*, const RE::NiPoint3&);
            using MoveLoadedArea_t = void (*)(RE::TES*, const RE::NiPoint3&, bool, RE::TESObjectCELL*);
            using ReturnToLastGood_t = void (*)(RE::PlayerCharacter*, bool);
            using AddReference_t = void (*)(RE::TESObjectCELL*, RE::TESObjectREFR*, bool);

            IsPointInCell_t g_isPointInCell = nullptr;
            MoveLoadedArea_t g_moveLoadedArea = nullptr;
            AddReference_t g_addReference = nullptr;

            struct Place {
                RE::TESWorldSpace* world = nullptr;
                RE::NiPoint3 position;
            };
            // Written and read only by the frame's own cell check.
            Place g_lastPlace;
            bool g_away = false;

            void BringBack(RE::PlayerCharacter& a_player, RE::TESObjectCELL& a_cell, const RE::NiPoint3& a_position)
            {
                const auto& stored = a_player.lastKnownGoodPosition;
                // Not in his cell: the place is from before a load, and the save's own is the better one.
                if (g_lastPlace.world && g_lastPlace.world == a_cell.worldSpace && g_isPointInCell(&a_cell, g_lastPlace.position)) {
                    a_player.lastKnownGoodPosition = { g_lastPlace.position.x, g_lastPlace.position.y, g_lastPlace.position.z };
                    a_player.lastKnownGoodLocation = g_lastPlace.world;
                }
                const bool known = a_player.lastKnownGoodLocation == a_cell.worldSpace && OnGrid(stored.x, stored.y, stored.z);
                static std::atomic<std::uint32_t> reports{};
                if (reports.fetch_add(1) < 20)
                    spdlog::warn("player outside the world: at {} {} {}, last in cell {:08X}, {}; {} {} {} {}", a_position.x, a_position.y, a_position.z,
                        a_cell.GetFormID(), a_player.GetMountHandle().get() ? "riding" : "on foot", known ? "goes back to" : "stays, no usable place is known, last was",
                        stored.x, stored.y, stored.z);
                if (known)
                    REL::Relocation<ReturnToLastGood_t>{ ids::ReturnToLastKnownGoodPosition }(&a_player, true);
            }

            // Asked by the frame's check for a player who walked out of his outdoor cell. A yes leaves the loaded area where it is.
            bool IsPointInCell(RE::TESObjectCELL* a_cell, const RE::NiPoint3& a_position)
            {
                if (OnGrid(a_position.x, a_position.y, a_position.z)) {
                    g_away = false;
                    g_lastPlace = { a_cell->worldSpace, a_position };
                    return g_isPointInCell(a_cell, a_position);
                }
                // The end of the last frame may have asked to load the area around that place, which would unload the one he goes back to.
                const auto* queued = REL::Relocation<const RE::NiPoint3*>{ ids::QueuedAreaPosition }.get();
                if (!OnGrid(queued->x, queued->y, queued->z))
                    *REL::Relocation<bool*>{ ids::AreaMoveQueued }.get() = false;
                if (!std::exchange(g_away, true))
                    if (auto* player = RE::PlayerCharacter::GetSingleton())
                        BringBack(*player, *a_cell, a_position);
                return true;
            }

            // Moving the loaded area can delete the cell the player is still in, and the caller then asks that cell for its world.
            // The callers are patched to take the world from here.
            RE::TESWorldSpace* MoveLoadedArea(RE::TES* a_tes, const RE::NiPoint3& a_position, bool a_queue, RE::TESObjectCELL* a_next)
            {
                const auto* cell = RE::PlayerCharacter::GetSingleton()->GetParentCell();
                auto* world = cell && cell->IsExterior() ? cell->worldSpace : nullptr;
                g_moveLoadedArea(a_tes, a_position, a_queue, a_next);
                return world;
            }

            // Hooked at its entry and not at the frame's calls: Addictol replaces those later, and only when they are the game's own.
            void AddReference(RE::TESObjectCELL* a_cell, RE::TESObjectREFR* a_reference, bool a_flag)
            {
                if (a_cell)
                    return g_addReference(a_cell, a_reference, a_flag);
                static std::atomic<std::uint32_t> reports{};
                if (reports.fetch_add(1) < 20)
                    spdlog::warn("no cell to put {:08X} in; it stays without one", a_reference ? a_reference->GetFormID() : 0);
            }

            struct Check {
                std::uintptr_t isPointInCell;
                std::uintptr_t moveLoadedArea;
                std::uintptr_t readWorld;
                std::span<const std::uint8_t> readWorldBytes;
                std::array<std::uint8_t, 3> takeWorld;
            };

            void Install(std::size_t a_runtime)
            {
                const auto frame = Address(ids::StartOfFrameUpdate);
                const auto idle = Address(ids::OnIdle);
                const std::array<Check, 2> checks{ {
                    { frame + 0x69, frame + 0xCD, frame + 0xD2, ids::kReadWorldFrame, { 0x48, 0x8B, 0xF8 } },  // mov rdi, rax
                    { idle + 0x207, idle + 0x261, idle + 0x266, ids::kReadWorldIdle, { 0x4C, 0x8B, 0xC8 } },   // mov r9, rax
                } };
                const auto isPointInCell = Address(ids::IsPointInCellExterior);
                const auto moveLoadedArea = Address(ids::UpdateCurrentGridCell);
                // From 1.10.984 on Main::OnIdle has a copy of the check in place of the call.
                const auto used = std::span{ checks }.first(a_runtime == 0 ? 1 : 2);
                for (const auto& check : used)
                    if (!Calls("player outside the world", check.isPointInCell, isPointInCell) ||
                        !Calls("player outside the world", check.moveLoadedArea, moveLoadedArea) ||
                        !VerifySite("player outside the world", check.readWorld, check.readWorldBytes))
                        return;
                g_isPointInCell = reinterpret_cast<IsPointInCell_t>(isPointInCell);
                g_moveLoadedArea = reinterpret_cast<MoveLoadedArea_t>(moveLoadedArea);
                for (const auto& check : used) {
                    g_trampoline.write_call<5>(check.isPointInCell, &IsPointInCell);
                    g_trampoline.write_call<5>(check.moveLoadedArea, &MoveLoadedArea);
                    REL::WriteSafeFill(check.readWorld, kNop, check.readWorldBytes.size());
                    REL::WriteSafe(check.readWorld, check.takeWorld.data(), check.takeWorld.size());
                }
                spdlog::info("player outside the world: installed");

                const auto add = Address(ids::AddReference);
                if (VerifySite("no cell to add to", add, ids::kAddReferenceEntry) &&
                    fusionframework::hooks::Install({ add, reinterpret_cast<void*>(&AddReference), reinterpret_cast<void**>(&g_addReference) }, "no cell to add to"))
                    spdlog::info("no cell to add to: installed");
            }
        }

        namespace savelocation {
            // An object that a plugin marks as persistent but stores among a cell's temporary ones has no cell once that cell
            // unloads. The game writes the form id of an object's cell or world into the save without a test.
            using SaveLocationForm_t = const void* (*)(RE::TESObjectREFR*);
            SaveLocationForm_t g_saveLocationForm = nullptr;

            // Its form id is 0: a load finds no such place and leaves the object where its plugin puts it.
            const void* FormOrNowhere(RE::TESObjectREFR* a_reference)
            {
                alignas(RE::TESForm) static constexpr std::array<std::byte, sizeof(RE::TESForm)> kNowhere{};
                if (const auto* form = g_saveLocationForm(a_reference))
                    return form;
                static std::atomic<std::uint32_t> reports{};
                if (reports.fetch_add(1) < 20) {
                    const auto* file = a_reference ? a_reference->GetFile() : nullptr;
                    spdlog::warn("save without a cell: {:08X} ({}) is in no cell or world; saved without a place", a_reference ? a_reference->GetFormID() : 0,
                        file ? file->GetFilename() : "no plugin");
                }
                return kNowhere.data();
            }

            void Install()
            {
                const auto entry = Address(ids::SaveLocationForm);
                if (VerifySite("save without a cell", entry, ids::kSaveLocationFormEntry) &&
                    fusionframework::hooks::Install({ entry, reinterpret_cast<void*>(&FormOrNowhere), reinterpret_cast<void**>(&g_saveLocationForm) }, "save without a cell"))
                    spdlog::info("save without a cell: installed");
            }
        }

        namespace water {
            // A script can move a floating object into a room that is not loaded. The water it was in keeps it in its list, and
            // reads the physics world of its cell, which that room has none of. The entry stays: the water takes entries out by
            // body number, and that number can belong to another object by now.
            constexpr std::size_t kPhysicsWorld = 0x60;  // bhkWorld's hknpBSWorld

            bool HasPhysicsWorld(const RE::TESObjectREFR* a_reference)
            {
                const auto* cell = a_reference->GetParentCell();
                const auto* world = cell ? reinterpret_cast<const std::byte*>(cell->GetbhkWorld()) : nullptr;
                return world && *reinterpret_cast<void* const*>(world + kPhysicsWorld);
            }

            void ReportOnce(const RE::TESObjectREFR* a_reference)
            {
                static std::atomic_flag reported;
                if (!reported.test_and_set())
                    spdlog::warn("moved out of the water: {:08X} is in a cell without physics; the water leaves it alone", a_reference->GetFormID());
            }

            // The caller reads the physics world out of the answer and copes when there is none, as for an object without a cell.
            const void* WorldOrEmpty(const RE::TESObjectCELL* a_cell)
            {
                alignas(void*) static constexpr std::array<std::byte, kPhysicsWorld + sizeof(void*)> kEmpty{};
                const auto* world = a_cell->GetbhkWorld();
                return world ? static_cast<const void*>(world) : kEmpty.data();
            }

            using PlayerInWater_t = bool (*)(RE::TESObjectREFR*, std::uint32_t, float, float);
            using ApplyCurrent_t = void (*)(float, RE::TESObjectREFR*, std::uint32_t, const void*);
            PlayerInWater_t g_playerInWater = nullptr;
            ApplyCurrent_t g_applyCurrent = nullptr;

            bool PlayerInWater(RE::TESObjectREFR* a_player, std::uint32_t a_body, float a_height, float a_time)
            {
                return HasPhysicsWorld(a_player) && g_playerInWater(a_player, a_body, a_height, a_time);
            }

            void ApplyCurrent(float a_time, RE::TESObjectREFR* a_reference, std::uint32_t a_body, const void* a_actions)
            {
                if (HasPhysicsWorld(a_reference))
                    return g_applyCurrent(a_time, a_reference, a_body, a_actions);
                ReportOnce(a_reference);
            }

            void Install(std::size_t a_runtime)
            {
                const auto site = Address(ids::ProcessInWater) + ids::kInWaterWorldCall[a_runtime];
                if (Calls("moved out of the water", site, Address(RE::ID::TESObjectCELL::GetbhkWorld)))
                    g_trampoline.write_call<5>(site, &WorldOrEmpty);

                const auto player = Address(ids::PlayerProcessInWater), current = Address(ids::ApplyCurrent);
                if (VerifySite("moved out of the water", player, a_runtime == 0 ? ids::kPlayerInWaterEntryOg : ids::kPlayerInWaterEntryAe) &&
                    VerifySite("moved out of the water", current, a_runtime == 0 ? ids::kApplyCurrentEntryOg : ids::kApplyCurrentEntryAe)) {
                    const std::array<fusionframework::hooks::Hook, 2> hooks{ {
                        { player, reinterpret_cast<void*>(&PlayerInWater), reinterpret_cast<void**>(&g_playerInWater) },
                        { current, reinterpret_cast<void*>(&ApplyCurrent), reinterpret_cast<void**>(&g_applyCurrent) },
                    } };
                    if (fusionframework::hooks::Install(hooks, "moved out of the water"))
                        spdlog::info("moved out of the water: installed");
                }
            }
        }

        namespace queststop {
            using ClearAliases_t = void (*)(RE::TESQuest*);
            using CancelTask_t = void (*)(void*, void*, void*);
            ClearAliases_t g_clearAliases = nullptr;

            constexpr std::size_t kTaskState = 0x34;  // 2 to 4: a thread is working on it

            // The game locks the loading of persistent objects and then waits for the quest's own loading task, which needs that
            // lock for each of its objects: a freeze for good. Without the lock the wait ends, and the game's own cancel finds nothing to do.
            void ClearAliases(RE::TESQuest* a_quest)
            {
                if (auto* task = *reinterpret_cast<std::byte**>(&a_quest->promoteTask)) {
                    const auto state = *reinterpret_cast<const volatile std::int32_t*>(task + kTaskState);
                    static std::atomic<std::uint32_t> reports{};
                    if (state >= 2 && state <= 4 && reports.fetch_add(1) < 20)
                        spdlog::info("quest stop: {:08X} stops while its objects load; waiting for them first", a_quest->GetFormID());
                    REL::Relocation<CancelTask_t>{ ids::CancelTask }(*REL::Relocation<void**>{ ids::IOManager }.get(), task, nullptr);
                }
                g_clearAliases(a_quest);
            }

            void Install()
            {
                const auto clear = Address(ids::ClearAliases);
                if (VerifySite("quest stop", clear, ids::kClearAliasesEntry) && VerifySite("quest stop", clear + 0x3D, ids::kLoadPromoteTask) &&
                    Calls("quest stop", clear + 0x56, Address(ids::CancelTask)) &&
                    fusionframework::hooks::Install({ clear, reinterpret_cast<void*>(&ClearAliases), reinterpret_cast<void**>(&g_clearAliases) }, "quest stop"))
                    spdlog::info("quest stop: installed");
            }
        }

        // Destroying an object's handle can lose a reference another thread takes at that moment. All sites or none: a site that
        // differs means another mod has changed how the count and the handle share the word (Addictol's bRefExtended).
        void InstallHandleCount(std::size_t a_runtime)
        {
            std::vector<std::uintptr_t> sites;
            for (const auto& clear : ids::kHandleClears)
                if (clear.offset[a_runtime])
                    sites.push_back(Address(clear.function) + clear.offset[a_runtime]);
            for (const auto site : sites)
                if (!ClearsHandle(std::span<const std::uint8_t, 11>{ reinterpret_cast<const std::uint8_t*>(site), 11 })) {
                    spdlog::warn("object handles unchanged: {:X} differs, another mod has changed it", site);
                    return;
                }
            for (const auto site : sites)
                REL::WriteSafe(site, kClearHandleLocked.data(), kClearHandleLocked.size());
            spdlog::info("object handles: {} places change the reference count safely", sites.size());
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("world crashes");
        if (!og)
            return;
        const std::size_t runtime = *og ? 0 : REX::FModule::IsRuntimeNG() ? 1 : 2;
        g_trampoline.create(1024);
        missingbase::Install(runtime);
        playergrid::Install(runtime);
        savelocation::Install();
        water::Install(runtime);
        queststop::Install();
        InstallHandleCount(runtime);
    }
}
