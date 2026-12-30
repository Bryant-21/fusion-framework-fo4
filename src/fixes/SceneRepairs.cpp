#include "fusionframework/Game.h"

#include "SceneRepairs.h"
#include "SceneRepairsRules.h"
#include "PatchRuntime.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "../weather/Weather.h"

#include <atomic>
#include <cstring>
#include <intrin.h>
#include <string>

namespace fusionfixes::scene {
    namespace {
        namespace ids = fusionframework::ids::SceneRepairs;

        struct {
            std::atomic_bool beams, stays, cells, fine, fadedLamps, report;
            std::atomic<float> smallestShare;
        } switches;

        std::int64_t Now()
        {
            LARGE_INTEGER now;
            ::QueryPerformanceCounter(&now);
            return now.QuadPart;
        }

        double Milliseconds(std::int64_t a_ticks)
        {
            static const double perMillisecond = [] {
                LARGE_INTEGER frequency;
                ::QueryPerformanceFrequency(&frequency);
                return static_cast<double>(frequency.QuadPart) / 1000.0;
            }();
            return static_cast<double>(a_ticks) / perMillisecond;
        }

        struct Meter {
            std::atomic<std::uint64_t> count;
            std::atomic<std::int64_t> ticks, longest;

            void Add(std::int64_t a_ticks)
            {
                count.fetch_add(1, std::memory_order_relaxed);
                ticks.fetch_add(a_ticks, std::memory_order_relaxed);
                auto most = longest.load(std::memory_order_relaxed);
                while (a_ticks > most && !longest.compare_exchange_weak(most, a_ticks, std::memory_order_relaxed)) {}
            }

            // Empties the meter.
            std::string Text()
            {
                const auto n = count.exchange(0);
                const auto sum = ticks.exchange(0), most = longest.exchange(0);
                return std::format("{} (mean {:.3f} ms, longest {:.3f} ms)", n, n ? Milliseconds(sum) / static_cast<double>(n) : 0.0, Milliseconds(most));
            }
        };

        // Since the last report.
        struct {
            Meter queries, jobs, bufferWaits, rainMaps;
            std::atomic<std::uint64_t> listed, failed, lamps, faded, beams, sameRainMaps;
            std::uint64_t frames;
            std::int64_t since;
        } seen;

        void Count(std::atomic<std::uint64_t>& a_counter, std::uint64_t a_n = 1) { a_counter.fetch_add(a_n, std::memory_order_relaxed); }
        bool Reporting() { return switches.report.load(std::memory_order_relaxed); }

        void FollowSettings()
        {
            static std::uint64_t revision = ~0ULL;
            const auto now = fusionframework::config::Revision();
            if (std::exchange(revision, now) == now)
                return;
            const auto toml = fusionframework::FrameworkToml().LoadShared();
            bool changed = false;
            const auto follow = [&](std::atomic_bool& a_switch, const char* a_key) {
                const bool on = toml->GetBool("Fixes", a_key, false);
                changed |= a_switch.exchange(on) != on;
            };
            follow(switches.beams, "bBeamsAlwaysDrawn");
            follow(switches.stays, "bWorldStaysVisible");
            follow(switches.cells, "bFewerCellStops");
            follow(switches.fine, "bFinerVisibility");
            follow(switches.fadedLamps, "bSkipFadedLamps");
            const float share = SmallestShare(toml->GetInt("Fixes", "iSkipTinyObjects", 0));
            changed |= switches.smallestShare.exchange(share) != share;
            follow(switches.report, "devDrawReport");
            if (!changed)
                return;
            seen.since = 0;
            spdlog::info("scene repairs: beams {}, world stays visible {}, fewer cell stops {}, finer visibility {}, faded lamps skipped {}, "
                         "smallest object {:.0f} pixels, report {}",
                switches.beams.load(), switches.stays.load(), switches.cells.load(), switches.fine.load(), switches.fadedLamps.load(),
                share * 1920.0F * 1080.0F, switches.report.load());
        }

        // ---- Beams

        // The controller of a beam asks once in its life for its mesh to be built, and does not look at the answer. With
        // another beam in the queue at that moment the answer is no, and that beam is never drawn. Whoever holds the queue
        // lets go after a few instructions.
        using Attach_t = bool (*)(void*, void*);
        Attach_t attach{};
        bool Attach(void* a_queue, void* a_task)
        {
            if (attach(a_queue, a_task))
                return true;
            Count(seen.beams);
            if (!switches.beams.load(std::memory_order_relaxed))
                return false;
            do
                _mm_pause();
            while (!attach(a_queue, a_task));
            return true;
        }

        // ---- What the camera sees

        using DoQuery_t = bool (*)(void*, void*, RE::BSTArray<std::uint32_t>*, void*, bool, const RE::NiPoint3*, float, void*, void*, bool,
            const RE::NiPoint3*, float, void*, void*);
        DoQuery_t doQuery{};
        bool offForThisFrame{};

        bool DoQuery(void* a_self, void* a_camera, RE::BSTArray<std::uint32_t>* a_ids, void* a_objects, bool a_shadows, const RE::NiPoint3* a_light,
            float a_shadowFar, void* a_shadowIds, void* a_shadowObjects, bool a_rain, const RE::NiPoint3* a_direction, float a_distance,
            void* a_rainIds, void* a_rainObjects)
        {
            RE::NiPoint3 fall;
            if (!a_rain && fusionframework::weather::AskForRain(fall, a_distance)) {
                a_rain = true;
                a_direction = &fall;
            }
            const auto start = Now();
            const bool found = doQuery(a_self, a_camera, a_ids, a_objects, a_shadows, a_light, a_shadowFar, a_shadowIds, a_shadowObjects, a_rain,
                a_direction, a_distance, a_rainIds, a_rainObjects);
            if (Reporting()) {
                seen.queries.Add(Now() - start);
                if (found)
                    Count(seen.listed, a_ids->size());
            }
            if (found)
                return true;
            Count(seen.failed);
            // The renderer does not look at the answer either and would draw empty lists. It asks right after this call
            // whether precomputed visibility is on, and without it draws everything in view.
            if (switches.stays && !RE::BSPreCulledObjects::QTempDisabled()) {
                RE::BSPreCulledObjects::SetTempDisabled(true, false);
                offForThisFrame = true;
            }
            return false;
        }

        // The game sets this every frame from the region of the player's cell.
        using SetFineReach_t = void (*)(float);
        SetFineReach_t setFineReach{};
        void SetFineReach(float a_reach) { setFineReach(FineReach(a_reach, switches.fine.load(std::memory_order_relaxed))); }

        // Room for the fields after the last one the library reads.
        struct ObjectLimits {
            float reference[3]{};
            float distanceScale = 1.0F;
            std::uint32_t hasReference = 0;
            float smallestShare = 0.0F;
            float unused[4]{};
        };
        static_assert(offsetof(ObjectLimits, distanceScale) == 0xC && offsetof(ObjectLimits, smallestShare) == 0x14);

        using Search_t = int (*)(void*, unsigned, void*, const void*, float, float, const ObjectLimits*, int, int, int);
        Search_t search{};
        int Search(void* a_query, unsigned a_flags, void* a_visibility, const void* a_camera, float a_distance, float a_fine, const ObjectLimits* a_limits,
            int a_job, int a_jobs, int a_unused)
        {
            ObjectLimits limits;
            limits.smallestShare = switches.smallestShare.load(std::memory_order_relaxed);
            if (!a_limits && limits.smallestShare > 0.0F)
                a_limits = &limits;
            if (!Reporting())
                return search(a_query, a_flags, a_visibility, a_camera, a_distance, a_fine, a_limits, a_job, a_jobs, a_unused);
            const auto start = Now();
            const auto result = search(a_query, a_flags, a_visibility, a_camera, a_distance, a_fine, a_limits, a_job, a_jobs, a_unused);
            seen.jobs.Add(Now() - start);
            return result;
        }

        // ---- Walking into a cell

        using CombinedReady_t = bool (*)(RE::TESObjectCELL*);
        using VisibilityReady_t = bool (*)(void*, std::uint32_t);
        using LoadQueued_t = std::uint64_t (*)(void*, std::uint32_t);
        CombinedReady_t combinedReady{};
        VisibilityReady_t visibilityReady{};
        LoadQueued_t loadQueued{};
        // Why the game is about to stop, for its line in the log.
        std::uint32_t stopCell{};
        const char* stopReason = "asked for elsewhere";

        bool CombinedReady(RE::TESObjectCELL* a_cell)
        {
            if (combinedReady(a_cell))
                return true;
            static REL::Relocation<std::uint32_t (*)(void**, RE::TESObjectCELL*)> check{ ids::CheckCombinedGeometry };
            const bool never = a_cell->loadedData && NeverComes(check(&a_cell->loadedData->combinedGeometry, a_cell), a_cell->IsAttached());
            if (never && switches.cells) {
                spdlog::info("cell entry: {:08X} has no files for its merged scenery; not waited for", a_cell->GetFormID());
                return true;
            }
            stopCell = a_cell->GetFormID();
            stopReason = never ? "its merged scenery has no files" : "its merged scenery is on its way";
            return false;
        }

        // Until the cell's visibility is there the camera update keeps precomputed visibility off, as after any other
        // absence of it, and turns it on again by itself.
        bool VisibilityReady(void* a_data, std::uint32_t a_cell)
        {
            if (visibilityReady(a_data, a_cell))
                return true;
            if (switches.cells) {
                spdlog::info("cell entry: {:08X} is drawn without its visibility data until that has loaded", a_cell);
                RE::BSPreCulledObjects::SetTempDisabled(true, true);
                return true;
            }
            stopCell = a_cell;
            stopReason = "its visibility data is on its way";
            return false;
        }

        std::uint64_t LoadQueued(void* a_manager, std::uint32_t a_priority)
        {
            const auto start = Now();
            const auto result = loadQueued(a_manager, a_priority);
            spdlog::info("cell entry: the game stopped for {:.0f} ms at {:08X}: {}", Milliseconds(Now() - start), stopCell,
                std::exchange(stopReason, "asked for elsewhere"));
            return result;
        }

        // Fusion World may have taken these calls first; whatever stands there is called.
        template <class F>
        void TakeCall(REL::Trampoline& a_trampoline, std::uintptr_t a_site, F* a_hook, F*& a_original)
        {
            std::int32_t distance;
            std::memcpy(&distance, reinterpret_cast<const void*>(a_site + 1), sizeof(distance));
            a_original = reinterpret_cast<F*>(a_site + 5 + distance);
            a_trampoline.write_call<5>(a_site, a_hook);
        }

        void InstallCellEntry(bool a_og)
        {
            const auto idle = REL::Relocation<std::uintptr_t>{ ids::OnIdle }.address();
            const auto combined = idle + (a_og ? 0x1CF : 0x451), visibility = idle + (a_og ? 0x1EB : 0x46D), queue = idle + (a_og ? 0x177 : 0x3FE);
            for (const auto site : { combined, visibility, queue })
                if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
                    spdlog::warn("cell entry: unchanged, Main::OnIdle+{:X} is not a call", site - idle);
                    return;
                }
            static REL::Trampoline trampoline{ "FusionFramework_CellEntry" };
            trampoline.create(64);
            TakeCall(trampoline, combined, &CombinedReady, combinedReady);
            TakeCall(trampoline, visibility, &VisibilityReady, visibilityReady);
            TakeCall(trampoline, queue, &LoadQueued, loadQueued);
        }

        // ---- Lamps

        // The game works out here how far a lamp's fixture has faded, and draws the lamp all the same when nothing is left.
        using TestLamp_t = std::uint32_t (*)(RE::BSLight*, void*);
        TestLamp_t testLamp{};
        std::uint32_t TestLamp(RE::BSLight* a_light, void* a_process)
        {
            const auto result = testLamp(a_light, a_process);
            const bool faded = FadedOut(result, a_light->currentFade);
            if (Reporting()) {
                Count(seen.lamps, result != kLampLeftOut);
                Count(seen.faded, faded);
            }
            return faded && switches.fadedLamps.load(std::memory_order_relaxed) ? a_light->cullResult = kLampLeftOut : result;
        }

        // ---- Only measured

        // A draw whose small constant buffer is still in the graphics thread's queue. The buffer can be behind every mesh
        // and texture that is loading.
        using Wait_t = DWORD(WINAPI*)(HANDLE, DWORD, BOOL);
        Wait_t wait{};
        DWORD WINAPI BufferWait(HANDLE a_event, DWORD a_timeout, BOOL a_alertable)
        {
            const auto start = Now();
            const auto result = wait(a_event, a_timeout, a_alertable);
            if (Reporting())
                seen.bufferWaits.Add(Now() - start);
            return result;
        }

        void InstallBufferWait(bool a_og)
        {
            constexpr std::array<std::uint8_t, 5> kLoadAndCall{ 0x48, 0x8B, 0x09, 0xFF, 0x15 };
            const auto site = REL::Relocation<std::uintptr_t>{ ids::ProcessCommandBuffer }.address() + (a_og ? 0x3AA : 0x3CD);
            if (!VerifySite("draw report: waits for constant buffers", site - 3, kLoadAndCall))
                return;
            std::int32_t distance;
            std::memcpy(&distance, reinterpret_cast<const void*>(site + 2), sizeof(distance));
            wait = *reinterpret_cast<const Wait_t*>(site + 6 + distance);
            static REL::Trampoline trampoline{ "FusionFramework_BufferWait" };
            trampoline.create(16);
            trampoline.write_call<6>(site, &BufferWait);
        }

        using DrawRainMap_t = void (*)(RE::Precipitation*, void*);
        DrawRainMap_t drawRainMap{};
        void DrawRainMap(RE::Precipitation* a_self, void* a_emitter)
        {
            if (!Reporting())
                return drawRainMap(a_self, a_emitter);
            const auto start = Now();
            drawRainMap(a_self, a_emitter);
            seen.rainMaps.Add(Now() - start);
            static RE::Precipitation::OcclusionMatrix last{};
            const auto& matrix = RE::Precipitation::GetOcclusionMatrix();
            Count(seen.sameRainMaps, std::memcmp(last, matrix, sizeof(last)) == 0);
            std::memcpy(last, matrix, sizeof(last));
        }

        void WatchDrops()
        {
            static REL::Relocation<const std::uint32_t*> overflowFrame{ ids::DrawOverflowFrame };
            static REL::Relocation<const std::uint32_t*> depthCounts{ ids::EarlyDepthCounts };
            static DropWatch watch;
            static std::uint64_t quietUntil = 0;
            const auto dropped = watch.Frame(*overflowFrame, { depthCounts.get(), 6 });
            if (!dropped || ::GetTickCount64() < quietUntil)
                return;
            quietUntil = ::GetTickCount64() + 60'000;
            spdlog::warn("more objects in view than the game can draw:{}{}; reported once a minute",
                dropped.draws ? " a list of draws was full, some are missing" : "",
                dropped.depths ? std::format(" {} objects past the end of an early-depth list", dropped.depths) : "");
        }

        std::string Reflections()
        {
            struct Slot {
                void* texture;
                std::uint32_t unknown, lastUsed;
            };
            static_assert(sizeof(Slot) == 0x10);
            static REL::Relocation<const Slot* const*> table{ ids::ReflectionSlots };
            const auto* setting = RE::GetINISetting("iMaxNumberOfCubemapsPerFrame:Display");
            if (!setting || !*table)
                return "?";
            const std::span slots{ *table, static_cast<std::size_t>(setting->GetInt()) };
            return std::format("{} of {}", std::ranges::count_if(slots, [](const Slot& a_slot) { return a_slot.texture != nullptr; }), slots.size());
        }

        void Report()
        {
            constexpr double kEvery = 10'000;
            const auto now = Now();
            if (!Reporting())
                return;
            const bool first = seen.since == 0;
            ++seen.frames;
            const auto passed = Milliseconds(now - seen.since);
            if (!first && passed < kEvery)
                return;
            const auto frames = static_cast<double>(std::exchange(seen.frames, 0));
            seen.since = now;
            const auto take = [](std::atomic<std::uint64_t>& a_counter) { return a_counter.exchange(0); };
            const auto queried = seen.queries.count.load();
            const auto failed = take(seen.failed), listed = take(seen.listed);
            const auto lamps = take(seen.lamps), faded = take(seen.faded), same = take(seen.sameRainMaps), beams = take(seen.beams);
            const auto queries = seen.queries.Text(), jobs = seen.jobs.Text(), waits = seen.bufferWaits.Text(), rain = seen.rainMaps.Text();
            // The counts from before a switch changed belong to no one.
            if (first)
                return;
            const auto answered = queried > failed ? queried - failed : 0;
            spdlog::info("draw report: {:.2f} ms a frame over {:.0f} frames | visibility: {:.0f} objects listed, asked {}, {} failed, searches {} | "
                         "lamps a frame: {:.1f}, {:.1f} of them faded out | beams refused {} | buffer waits {} | rain map {}, {} unchanged | "
                         "reflection cubes {}",
                passed / frames, frames, answered ? static_cast<double>(listed) / static_cast<double>(answered) : 0.0, queries, failed, jobs,
                static_cast<double>(lamps) / frames, static_cast<double>(faded) / frames, beams, waits, rain, same, Reflections());
        }

        // The last thing a drawn frame does with the lists of visible objects.
        using EndFrame_t = void (*)();
        EndFrame_t endFrame{};
        void EndFrame()
        {
            endFrame();
            // Before the camera update, which would take it for an absence of the cell's data.
            if (std::exchange(offForThisFrame, false))
                RE::BSPreCulledObjects::SetTempDisabled(false, false);
            FollowSettings();
            WatchDrops();
            Report();
        }

        using InitReflections_t = void (*)();
        InitReflections_t initReflections{};
        void InitReflections()
        {
            // A slot travels to the shader as one of 255 values, so more would do; each costs 0.5 MB of video memory.
            constexpr std::int32_t kSlots = 128;
            if (auto* setting = RE::GetINISetting("iMaxNumberOfCubemapsPerFrame:Display"); setting && setting->GetInt() < kSlots) {
                spdlog::info("reflections: room for {} cubes instead of {}", kSlots, setting->GetInt());
                setting->SetInt(kSlots);
            }
            initReflections();
        }

        template <class F>
        bool Hook(const char* a_feature, const REL::VariantID& a_target, F a_detour, F& a_original)
        {
            return fusionframework::hooks::Install(
                fusionframework::hooks::Hook{ a_target, reinterpret_cast<void*>(a_detour), reinterpret_cast<void**>(&a_original) }, a_feature);
        }
    }

    void InstallReflections()
    {
        if (VerifiedRuntime("more reflections"))
            Hook("more reflections", ids::InitReflections, &InitReflections, initReflections);
    }

    void Install()
    {
        const auto runtime = VerifiedRuntime("scene repairs");
        // Weather effects ask for their rain mask in this one, on every runtime.
        const bool query = Hook("visibility query", ids::DoQuery, &DoQuery, doQuery);
        if (!runtime || !query || !Hook("end of the drawn frame", ids::EndFrame, &EndFrame, endFrame))
            return;
        Hook("beams always drawn", ids::AttachTask, &Attach, attach);
        Hook("finer visibility", ids::SetFineReach, &SetFineReach, setFineReach);
        Hook("tiny objects", ids::SearchVisibility, &Search, search);
        Hook("faded lamps", RE::ID::BSLight::TestFrustumCull, &TestLamp, testLamp);
        Hook("draw report: rain map", RE::ID::Precipitation::RenderOcclusionMapImpl, &DrawRainMap, drawRainMap);
        InstallCellEntry(*runtime);
        InstallBufferWait(*runtime);
        FollowSettings();
    }
}
