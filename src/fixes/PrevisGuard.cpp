#include "fusionframework/Game.h"

#include "fusionframework/FileSize.h"
#include "fusionframework/PlayerUpdate.h"

#include "../CellScenery.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "../PrecombinedInternal.h"
#include "PatchRuntime.h"
#include "PrevisGuard.h"
#include "PrevisGuardCore.h"
#include "ScriptedScenery.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <thread>

namespace fusionfixes::previsguard {
    namespace {
        // The first argument holds the address of the caller's file pointer, not the pointer itself.
        using Check = void (*)(RE::TESFile* const* const*, RE::TESForm*, RE::TESObjectCELL*);
        Check g_original = nullptr;
        bool (*g_loadCell)(RE::TESObjectCELL*, RE::TESFile*) = nullptr;
        void (*g_clear)(RE::TESObjectCELL*) = nullptr;
        std::uint32_t (*g_request)(void*, const char*, const void*) = nullptr;

        std::mutex g_mutex;  // cells load on the loader thread and on the main thread
        std::unique_ptr<Judge> g_judge;
        std::vector<const RE::TESFile*> g_files;  // as the judge counts them

        // All by cell.
        std::unordered_map<std::uint32_t, bool> g_kept;  // false: given up
        struct Dates {
            std::uint16_t visibility = 0;
            std::uint16_t merged = 0;
        };
        std::unordered_map<std::uint32_t, Dates> g_dates;  // of the last record that had any
        std::unordered_set<std::uint32_t> g_restored;      // a later record took the dates away, and they were put back
        std::unordered_set<std::uint32_t> g_toldMissing;
        std::unordered_set<std::uint32_t> g_blind;  // merged scenery kept without its visibility data
        struct Leaver {
            std::uint32_t reference = 0;
            bool master = false;  // read again with each load of the cell, so the answer can change while the game runs
            bool hole = false;
        };
        std::unordered_map<std::uint32_t, std::vector<Leaver>> g_leavers;
        std::atomic<bool> g_anyBlind{ false };

        std::unordered_map<std::uint32_t, std::uint32_t> g_scripted;  // out of the merged list, old copy still there: object to cell
        std::atomic<bool> g_anyScripted{ false };

        std::atomic<bool> g_started{ false };  // all plugins are loaded

        // The game's own function runs for a cell this guard has given up.
        thread_local bool t_dropping = false;

        struct Switches {
            bool keep, scripts, changes, ground, records, dates, loose, light;
            float holes;

            Switches()
            {
                const auto toml = fusionframework::FrameworkToml().LoadShared();
                const auto is = [&](const char* key) { return toml->GetBool("Precombines", key, false); };
                keep = is("bKeepPrevis");
                changes = keep && is("bKeepPrevisChangedObjects");
                // Taken out, an object can do what its script says; that is better than accepting the script and leaving it in.
                scripts = keep && !changes && is("bKeepPrevisWithScripts");
                ground = keep && is("bKeepPrevisNewGround");
                records = keep && is("bKeepPrevisCellRecords");
                dates = is("bRestorePrevisDates");
                loose = is("bMatchPrevisObjects");
                light = is("bLightPluginScenery");
                holes = static_cast<float>(toml->GetFloat("Precombines", "fKeepPrevisHoleTime", 3.0));
            }
        };

        bool IsMaster(const RE::TESFile& a_file) { return a_file.flags.all(RE::TESFile::RecordFlag::kMaster); }

        fusionframework::CombinedRefs* CombinedOf(const RE::TESObjectCELL& a_cell)
        {
            return a_cell.extraList ? a_cell.extraList->GetByType<fusionframework::CombinedRefs>() : nullptr;
        }

        std::string Where(const RE::TESObjectCELL& a_cell)
        {
            auto& cell = const_cast<RE::TESObjectCELL&>(a_cell);  // CommonLib's getters are not const
            return a_cell.IsInterior() ? "indoors" : std::format("({},{})", cell.GetDataX(), cell.GetDataY());
        }

        std::uint32_t LocalID(const RE::TESFile& a_file, std::uint32_t a_formID) { return a_formID & (a_file.IsLight() ? 0xFFF : 0xFFFFFF); }

        std::unique_ptr<Judge> MakeJudge(RE::TESDataHandler& a_handler)
        {
            std::vector<std::filesystem::path> plugins;
            const auto add = [&](const RE::TESFile* file) {
                if (file && file->IsActive()) {
                    plugins.push_back(std::filesystem::path(file->path) / file->GetFilename());
                    g_files.push_back(file);
                }
            };
            // `files` keeps the load order with light plugins in place; the active file loads last.
            for (const auto* file : a_handler.files)
                if (file != a_handler.activeFile)
                    add(file);
            add(a_handler.activeFile);
            return std::make_unique<Judge>(std::move(plugins));
        }

        std::optional<Key> KeyOf(RE::TESDataHandler& a_handler, std::uint32_t a_formID)
        {
            for (const auto* file : a_handler.files) {
                if (!file || !file->IsActive() || !file->IsFormInMod(a_formID))
                    continue;
                if (const auto plugin = g_judge->Find(std::string{ file->GetFilename() }))
                    return Key{ *plugin, LocalID(*file, a_formID) };
            }
            return std::nullopt;
        }

        std::uint32_t RuntimeID(const Key& a_key)
        {
            const auto& file = *g_files[a_key.plugin];
            return file.IsLight() ? 0xFE000000U | file.GetSmallFileCompileIndex() << 12 | (a_key.id & 0xFFF) :
                                    static_cast<std::uint32_t>(file.GetCompileIndex()) << 24 | a_key.id;
        }

        bool Ready()
        {
            auto* handler = RE::TESDataHandler::GetSingleton();
            if (handler && !g_judge)
                g_judge = MakeJudge(*handler);
            return handler != nullptr;
        }

        Answer Ask(std::uint32_t a_plugin, const Key& a_cell, const std::optional<Key>& a_reference, std::uint16_t a_date, const Switches& a_on)
        {
            return g_judge->Ask({ a_plugin, a_cell, a_reference, a_date, a_on.scripts, a_on.changes, a_on.ground });
        }

        // Whether the views opened in this cell so far, and one more, stay within the time they may cost each frame.
        bool Affordable(std::uint32_t a_cell, std::uint32_t a_reference, const Switches& a_on)
        {
            const auto cell = g_leavers.find(a_cell);
            const auto holes = cell == g_leavers.end() ? 0 : std::ranges::count_if(cell->second, [&](const Leaver& a_leaver) {
                return a_leaver.hole && a_leaver.reference != a_reference;
            });
            return static_cast<float>(holes + 1) * fusionframework::precombined::internal::OpeningCost() <= a_on.holes;
        }

        // Carries out what the judge said for one object or the ground of a kept cell. False: too many views would open.
        bool Follow(RE::TESObjectCELL& a_cell, const Answer& a_answer, std::uint32_t a_reference, bool a_master, const Switches& a_on)
        {
            namespace precombined = fusionframework::precombined;
            const auto id = a_cell.GetFormID();
            if (a_answer.visibilityLost) {
                g_blind.insert(id);
                g_anyBlind = true;
            }
            if (!a_answer.leaves)
                return true;
            const auto& [base, at, scale, stands] = *a_answer.leaves;
            const auto baseID = RuntimeID(base);
            const precombined::Place place{ { at[0], at[1], at[2] }, precombined::RefRotation({ at[3], at[4], at[5] }), scale };
            bool hole = false;
            if (const auto* form = RE::TESForm::GetFormByID<RE::TESBoundObject>(baseID); form && !stands) {
                const auto& [min, max] = std::pair{ form->boundData.boundMin, form->boundData.boundMax };
                const auto vec = [](const auto& a_point) {
                    return precombined::Vec3{ static_cast<float>(a_point.x), static_cast<float>(a_point.y), static_cast<float>(a_point.z) };
                };
                hole = precombined::previs::Opening::ForRemoval(place, { vec(min), vec(max) }).has_value();
            }
            if (hole && !Affordable(id, a_reference, a_on))
                return false;
            auto& leavers = g_leavers[id];
            std::erase_if(leavers, [&](const Leaver& a_leaver) { return a_leaver.reference == a_reference; });
            leavers.push_back({ a_reference, a_master, hole });
            // Every test of the game asks this list, so the object loads its own model from here on.
            if (auto* combined = CombinedOf(a_cell)) {
                combined->meshOf.erase(a_reference);
                // One that is there already stands only in the list of merged objects, and has to join the cell's own.
                if (auto* reference = RE::TESForm::GetFormByID<RE::TESObjectREFR>(a_reference); reference && combined->loaded.contains(reference)) {
                    combined->loaded.erase(reference);
                    static REL::Relocation<void (*)(RE::TESObjectCELL*, RE::TESObjectREFR*, bool)> add{ fusionframework::ids::PrevisGuard::AddReference };
                    add(&a_cell, reference, false);
                }
            }
            precombined::internal::HideBaked({ a_reference, id, baseID, place });
            return true;
        }

        void Forget(std::uint32_t a_cell)
        {
            if (g_leavers.erase(a_cell))
                fusionframework::precombined::internal::ForgetBaked(a_cell);
            g_blind.erase(a_cell);
        }

        void Log(std::string_view a_plugin, std::uint32_t a_reference, const RE::TESObjectCELL& a_cell, bool a_keep, std::string_view a_why,
            std::chrono::steady_clock::duration a_took = {})
        {
            const auto [known, added] = g_kept.try_emplace(a_cell.GetFormID(), a_keep);
            if (!added && known->second == a_keep)
                return;
            known->second = a_keep;
            const auto kept = std::ranges::count(g_kept, true, [](const auto& a_entry) { return a_entry.second; });
            const auto leavers = g_leavers.find(a_cell.GetFormID());
            spdlog::info("previs guard: cell {:08X} {} {}: {} from {}: {} [{:.1f} ms; {} objects taken out here; cells kept {}, given up {}]",
                a_cell.GetFormID(), Where(a_cell), a_keep ? "kept" : "given up",
                a_reference ? std::format("object {:08X}", a_reference) : std::string{ "ground or cell record" }, a_plugin, a_why,
                std::chrono::duration<double, std::milli>(a_took).count(), leavers == g_leavers.end() ? 0 : leavers->second.size(), kept, g_kept.size() - kept);
        }

        // The game's own conditions for dropping the bake, in its order.
        bool WouldDrop(const RE::TESFile& a_file, const RE::TESForm& a_child, bool a_ground, const RE::TESObjectCELL& a_cell)
        {
            const auto date = static_cast<std::uint16_t>(a_file.currentform.versionControl);
            if (!a_cell.preCombineDate || (date && date <= a_cell.preCombineDate))
                return false;
            static REL::Relocation<bool (*)(const RE::TESObjectCELL*, const RE::TESForm*)> combined{ fusionframework::ids::Precombined::IsCombinedObjectRef };
            return a_ground || (((a_child.GetFormID() ^ a_cell.GetFormID()) & 0xFF000000) == 0 && combined(&a_cell, &a_child));
        }

        void Hook(RE::TESFile* const* const* a_context, RE::TESForm* a_child, RE::TESObjectCELL* a_cell)
        {
            const auto* file = **a_context;
            const bool ground = a_child && a_child->Is(RE::ENUM_FORM_ID::kLAND);
            if (a_cell && file && (ground || (a_child && a_child->Is(RE::ENUM_FORM_ID::kREFR))) && WouldDrop(*file, *a_child, ground, *a_cell)) {
                std::scoped_lock lock(g_mutex);
                const auto start = std::chrono::steady_clock::now();
                const Switches on;
                const auto id = a_cell->GetFormID();
                const auto reference = ground ? 0 : a_child->GetFormID();
                Answer answer{ false, "bKeepPrevis is off" };
                if (on.keep) {
                    answer.why = "its plugin is unknown";
                    if (Ready()) {
                        auto& handler = *RE::TESDataHandler::GetSingleton();
                        const auto plugin = g_judge->Find(std::string{ file->GetFilename() });
                        const auto cell = KeyOf(handler, id);
                        const auto key = ground ? std::nullopt : KeyOf(handler, reference);
                        if (plugin && cell && (ground || key))
                            answer = Ask(*plugin, *cell, key, a_cell->preCombineDate, on);
                    }
                    if (answer.keep && !Follow(*a_cell, answer, reference, IsMaster(*file), on))
                        answer = { false, "too many walls are gone here (fKeepPrevisHoleTime)" };
                }
                Log(file->GetFilename(), reference, *a_cell, answer.keep, answer.why, std::chrono::steady_clock::now() - start);
                if (answer.keep)
                    return;
                // Without its dates the game would not have looked at this cell's objects, and kept its merged scenery. What was
                // taken out of it already stays out, or its old copy would stand beside it.
                if (g_restored.erase(id)) {
                    a_cell->visCalcDate = a_cell->preCombineDate = 0;
                    return;
                }
                Forget(id);
            }
            t_dropping = true;
            g_original(a_context, a_child, a_cell);
            t_dropping = false;
        }

        // All that is newer than the cell's bake at once: objects of .esp mods load at startup, when the cell's bake is not
        // known yet, so the check above never saw them.
        Answer DecideCell(RE::TESObjectCELL& a_cell, const Switches& a_on)
        {
            if (!Ready())
                return { false, "the load order is not known yet" };
            const auto id = a_cell.GetFormID();
            const auto cell = KeyOf(*RE::TESDataHandler::GetSingleton(), id);
            const auto* combined = CombinedOf(a_cell);
            if (!cell || !combined)
                return { false, "it has no list of merged objects" };
            if (g_judge->Settlement(*cell))
                return { false, "it belongs to a settlement" };
            std::vector<std::tuple<Answer, std::uint32_t, bool>> found;
            for (const auto& change : g_judge->Newer(*cell, a_cell.preCombineDate)) {
                const auto reference = change.reference ? RuntimeID(*change.reference) : 0;
                if (reference && (((reference ^ id) & 0xFF000000) != 0 || !combined->meshOf.contains(reference)))
                    continue;
                auto answer = Ask(change.plugin, *cell, change.reference, a_cell.preCombineDate, a_on);
                if (!answer.keep) {
                    answer.why = std::format("{} from {}: {}", reference ? std::format("object {:08X}", reference) : std::string{ "ground" },
                        g_files[change.plugin]->GetFilename(), answer.why);
                    return answer;
                }
                found.emplace_back(std::move(answer), reference, IsMaster(*g_files[change.plugin]));
            }
            for (const auto& [answer, reference, master] : found)
                if (!Follow(a_cell, answer, reference, master, a_on))
                    return { false, "too many walls are gone here (fKeepPrevisHoleTime)" };
            return { true, std::format("{} newer records looked at", found.size()) };
        }

        Answer Decided(RE::TESObjectCELL& a_cell, const Switches& a_on)
        {
            try {
                return DecideCell(a_cell, a_on);
            } catch (const std::exception& e) {
                return { false, e.what() };
            }
        }

        void Clear(RE::TESObjectCELL* a_cell)
        {
            if (!t_dropping && a_cell && a_cell->preCombineDate) {
                std::scoped_lock lock(g_mutex);
                const auto start = std::chrono::steady_clock::now();
                const Switches on;
                const auto answer = on.keep ? Decided(*a_cell, on) : Answer{ false, "bKeepPrevis is off" };
                const auto* file = a_cell->GetFile(-1);
                Log(file ? file->GetFilename() : "an unknown plugin", 0, *a_cell, answer.keep, answer.why, std::chrono::steady_clock::now() - start);
                if (answer.keep)
                    return;
                Forget(a_cell->GetFormID());
                g_restored.erase(a_cell->GetFormID());
            }
            g_clear(a_cell);
        }

        // The game compares the objects of this list by their number in the running game, but reads it as the plugin wrote it.
        void Translate(RE::BSTSet<std::uint32_t>& a_ids, RE::TESFile& a_file)
        {
            const std::vector<std::uint32_t> written(a_ids.begin(), a_ids.end());
            a_ids.clear();
            for (auto id : written) {
                RE::TESForm::AddCompileIndex(id, &a_file);
                // The visible list finds no objects of light plugins; those stay among the ones the game tests itself.
                if (id >> 24 != 0xFE)
                    a_ids.insert(id);
            }
        }

        bool IsSettlement(std::uint32_t a_cell)
        {
            if (!Ready())
                return true;
            try {
                const auto cell = KeyOf(*RE::TESDataHandler::GetSingleton(), a_cell);
                return !cell || g_judge->Settlement(*cell);
            } catch (const std::exception&) {
                return true;
            }
        }

        // The dates of a cell whose record is read. The game resets them before each record and leaves the merged list alone.
        void KeepDates(RE::TESObjectCELL& a_cell, const RE::TESFile& a_file, bool a_own, bool a_listed, bool a_sameMeshes)
        {
            const auto id = a_cell.GetFormID();
            if (a_cell.preCombineDate || a_cell.visCalcDate) {
                g_dates[id] = { a_cell.visCalcDate, a_cell.preCombineDate };
                g_restored.erase(id);
                return;
            }
            const auto known = g_dates.find(id);
            if (known == g_dates.end())
                return;
            if (a_own) {
                g_dates.erase(known);
                return;
            }
            // An outdoor cell is read again when it loads. Whether it belongs to a settlement is known by then.
            if (!a_listed && !g_started && !a_cell.IsInterior())
                return;
            const Switches on;
            const bool restore = a_listed ? a_sameMeshes && on.dates : on.records && !(g_started && IsSettlement(id));
            if (restore) {
                a_cell.visCalcDate = known->second.visibility;
                a_cell.preCombineDate = known->second.merged;
                g_restored.insert(id);
            }
            if (g_toldMissing.insert(id).second)
                spdlog::info("previs guard: cell {:08X} {}: the cell record of {} has {}: {}", id, Where(a_cell), a_file.GetFilename(),
                    a_listed ? "merged scenery without a date" : "no merged scenery and no dates",
                    restore ? "the earlier dates were put back" : IsMaster(a_file) ? "no visibility data while you are in it" : "the whole cell loses its bake");
        }

        // What left the merged list before leaves it again after the game has read the list anew.
        void TakeOutAgain(RE::TESObjectCELL& a_cell)
        {
            const auto found = g_leavers.find(a_cell.GetFormID());
            if (found == g_leavers.end())
                return;
            // Objects of .esp mods are in the cell already and the game never asks about them again: back in the list, one
            // would only be seen as its old copy.
            if (!Switches().changes && std::ranges::all_of(found->second, &Leaver::master)) {
                Forget(a_cell.GetFormID());
                return;
            }
            if (auto* combined = CombinedOf(a_cell))
                for (const auto& leaver : found->second)
                    combined->meshOf.erase(leaver.reference);
        }

        // Out of the list, the object loads its own model, which its scripts can reach.
        void TakeOutScripted(RE::TESObjectCELL& a_cell, const RE::TESFile& a_file)
        {
            const auto objects = ScriptedScenery(a_file.GetFilename());
            auto* combined = objects.empty() ? nullptr : CombinedOf(a_cell);
            if (!combined || combined->meshOf.empty())
                return;
            for (const auto object : objects) {
                const auto id = static_cast<std::uint32_t>(a_file.GetCompileIndex()) << 24 | object;
                // erase answers 0 for the last entry of the table, which it does take out
                if (combined->meshOf.contains(id)) {
                    combined->meshOf.erase(id);
                    g_scripted[id] = a_cell.GetFormID();
                    g_anyScripted = true;
                }
            }
        }

        // shortcut: the old copy is looked for where the object stands now; one a script moved in an earlier session keeps its copy
        void HideScripted()
        {
            const std::unique_lock lock(g_mutex, std::try_to_lock);
            if (!lock)
                return;
            std::erase_if(g_scripted, [](const auto& a_entry) {
                namespace precombined = fusionframework::precombined;
                const auto [id, cell] = a_entry;
                const auto* reference = RE::TESForm::GetFormByID<RE::TESObjectREFR>(id);
                const auto* base = reference ? reference->GetObjectReference() : nullptr;
                const auto* parent = reference ? reference->GetParentCell() : nullptr;
                if (!base || !parent || parent->GetFormID() != cell || !parent->IsAttached())
                    return false;
                const auto& [at, angle] = std::pair{ reference->data.location, reference->data.angle };
                precombined::internal::HideBaked({ id, cell, base->GetFormID(),
                    { { at.x, at.y, at.z }, precombined::RefRotation({ angle.x, angle.y, angle.z }),
                        reference->refScale ? static_cast<float>(reference->refScale) / 100.0F : 1.0F } });
                spdlog::info("previs guard: object {:08X} of cell {:08X} stands by itself, for its scripts", id, cell);
                return true;
            });
            g_anyScripted = !g_scripted.empty();
        }

        bool LoadCell(RE::TESObjectCELL* a_cell, RE::TESFile* a_file)
        {
            if (!a_cell || !a_file)
                return g_loadCell(a_cell, a_file);
            const auto id = a_cell->GetFormID();
            const bool own = a_file->IsFormInMod(id);
            // The game's own plugin writes its objects as the running game numbers them.
            const bool numbered = !a_file->IsLight() && !a_file->GetCompileIndex();
            const bool translate = !numbered && Switches().loose;
            // Whether a later record brings lists of its own shows only when the older ones are out of the way.
            auto* combined = own ? nullptr : CombinedOf(*a_cell);
            std::vector<std::uint32_t> meshes;
            const bool merged = combined && !combined->meshOf.empty();
            if (combined) {
                meshes.assign(combined->meshes.begin(), combined->meshes.end());
                combined->meshes.clear();
            }
            const auto looseOf = [&] { return translate && a_cell->extraList ? a_cell->extraList->GetByType<fusionframework::PrevisRefs>() : nullptr; };
            auto* loose = looseOf();
            std::vector<std::uint32_t> objects;
            if (loose) {
                objects.assign(loose->ids.begin(), loose->ids.end());
                loose->ids.clear();
            }

            const bool result = g_loadCell(a_cell, a_file);

            combined = own ? nullptr : CombinedOf(*a_cell);
            // A record can also bring an empty list, which takes the merged scenery away.
            const bool listed = combined && (!combined->meshes.empty() || (merged && combined->meshOf.empty()));
            const bool same = listed && std::ranges::equal(meshes, combined->meshes);
            if (combined && !listed)
                for (const auto mesh : meshes)
                    combined->meshes.push_back(mesh);
            loose = looseOf();
            const bool looseListed = loose && !loose->ids.empty();
            if (loose && !looseListed)
                for (const auto object : objects)
                    loose->ids.insert(object);

            if (looseListed)
                Translate(loose->ids, *a_file);
            if (own && a_file->IsLight() && a_cell->rootVisibilityCellID == 0xFFFFFFFF && Switches().light)
                a_cell->rootVisibilityCellID = id & 0xFFF;
            std::scoped_lock lock(g_mutex);
            KeepDates(*a_cell, *a_file, own, listed, same);
            TakeOutAgain(*a_cell);
            TakeOutScripted(*a_cell, *a_file);
            return result;
        }

        // The game asks for the merged files of a light plugin's cell by its number in the running game, which holds the
        // plugin's place among the light ones.
        std::uint32_t Request(void* a_task, const char* a_path, const void* a_args)
        {
            const auto name = a_path ? LightName(a_path) : std::nullopt;
            if (name && Switches().light) {
                const std::string folder{ PluginFolder(a_path) };
                auto* handler = RE::TESDataHandler::GetSingleton();
                if (!folder.empty() && handler && handler->LookupLoadedLightModByName(folder)) {
                    if (fusionframework::files::Size(("Meshes\\" + *name).c_str())) {
                        static std::atomic_flag told;
                        if (!told.test_and_set())
                            spdlog::info("light plugin scenery: {} is loaded as {}", a_path, *name);
                        return g_request(a_task, name->c_str(), a_args);
                    }
                }
            }
            return g_request(a_task, a_path, a_args);
        }

        void EachFrame(RE::PlayerCharacter*, float a_delta)
        {
            namespace internal = fusionframework::precombined::internal;
            static float since = 1;
            if ((since += a_delta) >= 1) {
                since = 0;
                const auto toml = fusionframework::FrameworkToml().LoadShared();
                internal::movingThings = toml->GetBool("Precombines", "bPeopleBehindOpenings", false);
                internal::SetWideInteriors(toml->GetBool("Precombines", "bLargeInteriors", false));
            }
            if (g_anyScripted)
                HideScripted();
            internal::TakeBaked();
            internal::Report(a_delta);
            if (!g_anyBlind)
                return;
            // A cell loading on the other thread may be reading plugins.
            const std::unique_lock lock(g_mutex, std::try_to_lock);
            if (!lock)
                return;
            // Only once its visibility file is there: the cells around still list this cell's merged scenery from it.
            for (const auto id : g_blind)
                if (auto* cell = RE::TESForm::GetFormByID<RE::TESObjectCELL>(id); cell && cell->IsAttached() && cell->visibilityData)
                    cell->visCalcDate = 0;
            g_anyBlind = !g_blind.empty();
        }
    }

    void ReadAhead()
    {
        if (!g_original)
            return;
        g_started = true;
        fusionframework::player::OnUpdate(0, &EachFrame);
        if (!fusionframework::FrameworkToml().LoadShared()->GetBool("Precombines", "bKeepPrevis", false))
            return;
        std::scoped_lock lock(g_mutex);
        if (!Ready())
            return;
        std::thread([] {
            const auto start = std::chrono::steady_clock::now();
            // Locked per plugin, so a cell load that asks meanwhile does not wait for the whole load order.
            for (bool more = true; more;) {
                std::scoped_lock reading(g_mutex);
                more = g_judge->ReadNext();
            }
            {
                // Interiors are read once, before the plugins' settlements were known.
                std::scoped_lock reading(g_mutex);
                std::erase_if(g_restored, [](std::uint32_t id) {
                    auto* cell = RE::TESForm::GetFormByID<RE::TESObjectCELL>(id);
                    if (!cell || !cell->IsInterior() || !IsSettlement(id))
                        return false;
                    cell->visCalcDate = cell->preCombineDate = 0;
                    return true;
                });
            }
            spdlog::info("previs guard: plugins read ahead in {:.1f} ms",
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
        }).detach();
    }

    void Install()
    {
        const auto og = VerifiedRuntime("previs guard");
        if (!og)
            return;
        // Down to the reads of the cell's bake date and the record's date.
        constexpr std::array<std::uint8_t, 59> expected{ 0x4D, 0x85, 0xC0, 0x74, 0x76, 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20,
            0x48, 0x8B, 0x01, 0x49, 0x8B, 0xF8, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0x08, 0x48, 0x85, 0xC9, 0x74, 0x51, 0x41, 0x0F, 0xB7, 0x80,
            0xEE, 0x00, 0x00, 0x00, 0x85, 0xC0, 0x74, 0x45, 0x0F, 0xB7, 0x89, 0xAC, 0x02, 0x00, 0x00, 0x85, 0xC9, 0x74, 0x04, 0x3B, 0xC1,
            0x73, 0x36 };
        namespace ids = fusionframework::ids::PrevisGuard;
        const auto address = [](const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); };
        const std::array<std::uint8_t, 8> request{ 0x48, 0x8B, 0xC4, 0x4C, 0x89, 0x40, 0x18, 0x48 };
        const std::array<std::uint8_t, 8> clear{ 0x40, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x80, 0x3D };
        const std::array<std::uint8_t, 7> load{ 0x40, 0x53, 0x55, 0x57, 0x41, static_cast<std::uint8_t>(*og ? 0x56 : 0x55), 0x41 };
        // A plugin with the same goal that took one of these functions first keeps it, and all of the guard stands aside.
        if (!VerifySite("previs guard", address(ids::ClearOutOfDateData), expected) || !VerifySite("previs guard", address(ids::ClearPreCalcedData), clear) ||
            !VerifySite("previs guard", address(ids::LoadCellRecord), load) || !VerifySite("previs guard", address(ids::RequestMergedMesh), request))
            return;
        const fusionframework::hooks::Hook hooks[]{
            { ids::ClearOutOfDateData, reinterpret_cast<void*>(&Hook), reinterpret_cast<void**>(&g_original) },
            { ids::ClearPreCalcedData, reinterpret_cast<void*>(&Clear), reinterpret_cast<void**>(&g_clear) },
            { ids::LoadCellRecord, reinterpret_cast<void*>(&LoadCell), reinterpret_cast<void**>(&g_loadCell) },
            { ids::RequestMergedMesh, reinterpret_cast<void*>(&Request), reinterpret_cast<void**>(&g_request) },
        };
        if (fusionframework::hooks::Install(hooks, "previs guard"))
            spdlog::info("previs guard: hooks installed, bKeepPrevis is {}{}", Switches().keep ? "on" : "off",
                ::GetModuleHandleW(L"RuntimePrevisBreaker.dll") ? "; Runtime Previs Breaker is loaded and decides about scrapped objects itself" : "");
    }
}
