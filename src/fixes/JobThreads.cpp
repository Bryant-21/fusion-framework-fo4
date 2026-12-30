#include "fusionframework/Game.h"
#include "JobThreads.h"

#include "../GameIDs.h"
#include "FixSettings.h"
#include "JobThreadsRules.h"
#include "PatchRuntime.h"

#include <atomic>
#include <chrono>
#include <optional>
#include <utility>

namespace fusionfixes::jobthreads {
    namespace {
        namespace ids = fusionframework::ids::JobThreads;
        using Clock = std::chrono::steady_clock;

        constexpr std::string_view kPriority = "job thread priority";
        constexpr std::string_view kQuests = "idle quests";
        // One line for a settled minute of each state, so a test need not switch again.
        constexpr std::uint32_t kReportFrames = 3600;

        std::uintptr_t g_threadProc = 0;
        std::atomic<HANDLE> g_thread{ nullptr };
        std::optional<int> g_priorityBefore;
        bool g_priorityOn = false;
        FrameTimes g_priorityFrames;

        void ServingThread(void* a_thread)
        {
            HANDLE self = nullptr;
            if (::DuplicateHandle(::GetCurrentProcess(), ::GetCurrentThread(), ::GetCurrentProcess(), &self, 0, FALSE, DUPLICATE_SAME_ACCESS))
                g_thread = self;
            reinterpret_cast<void (*)(void*)>(g_threadProc)(a_thread);
        }

        void ReportFrames()
        {
            if (g_priorityFrames.frames != 0)
                spdlog::info("{} ({}): {} of {} frames took more than twice the average of {:.1f} ms", kPriority, g_priorityOn ? "on" : "off",
                    g_priorityFrames.slow, g_priorityFrames.frames, g_priorityFrames.average);
        }

        void SetPriority(bool a_on)
        {
            if (g_priorityOn == a_on)
                return;
            ReportFrames();
            g_priorityFrames = {};
            g_priorityOn = a_on;
            const auto thread = g_thread.load();
            if (!thread) {
                spdlog::warn("{} unchanged: the game's thread was not seen starting", kPriority);
                return;
            }
            const int now = ::GetThreadPriority(thread);
            if (!a_on) {
                if (const auto before = std::exchange(g_priorityBefore, std::nullopt); before && ::SetThreadPriority(thread, *before))
                    spdlog::info("{}: back to {}", kPriority, *before);
            } else if (now == THREAD_PRIORITY_ERROR_RETURN || now >= THREAD_PRIORITY_NORMAL) {
                spdlog::info("{}: it is {} already, nothing to do", kPriority, now);
            } else if (::SetThreadPriority(thread, THREAD_PRIORITY_NORMAL)) {
                g_priorityBefore = now;
                spdlog::info("{}: raised from {} to normal", kPriority, now);
            }
        }

        std::uintptr_t g_addQuest = 0;
        std::atomic_bool g_questsOn{ false };
        // Written by the one thread that asks for the jobs, so no locked additions on this path.
        std::atomic_uint64_t g_questsAsked{ 0 };
        std::atomic_uint64_t g_questsIdle{ 0 };
        struct {
            std::uint64_t asked = 0;
            std::uint64_t idle = 0;
            std::uint32_t frames = 0;
        } g_questsFrom;

        void Count(std::atomic_uint64_t& a_counter) { a_counter.store(a_counter.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed); }

        // The job walks the quest's scenes twice and does nothing else.
        void AddQuestUpdateJob(RE::TESQuest* a_quest, void* a_list)
        {
            Count(g_questsAsked);
            if (a_quest && a_quest->scenes.size() == 0) {
                Count(g_questsIdle);
                if (g_questsOn.load(std::memory_order_relaxed))
                    return;
            }
            reinterpret_cast<void (*)(RE::TESQuest*, void*)>(g_addQuest)(a_quest, a_list);
        }

        void ReportQuests()
        {
            const double frames = g_questsFrom.frames;
            if (frames != 0)
                spdlog::info("{} ({}): {:.0f} quest jobs a frame, {:.0f} of them for quests without a scene{}", kQuests, g_questsOn ? "on" : "off",
                    (g_questsAsked - g_questsFrom.asked) / frames, (g_questsIdle - g_questsFrom.idle) / frames, g_questsOn ? ", left out" : "");
        }

        constexpr std::array<std::uint8_t, 21> kThreadOg{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x45, 0x33, 0xC9, 0x45, 0x33, 0xC0, 0x33, 0xC9, 0x33, 0xD2, 0xFF, 0x15 };
        constexpr std::array<std::uint8_t, 21> kThreadAe{ 0x41, 0x56, 0x48, 0x83, 0xEC, 0x40, 0x4C, 0x8B, 0xF1, 0x45, 0x33, 0xC9, 0x33, 0xC9, 0x45, 0x33, 0xC0, 0x33, 0xD2, 0xFF, 0x15 };
        constexpr std::array<std::uint8_t, 9> kQuestOg{ 0x48, 0x8B, 0xC2, 0x4C, 0x8B, 0xC1, 0x48, 0x8D, 0x15 };
        constexpr std::array<std::uint8_t, 9> kQuestAe{ 0x48, 0x8B, 0xC2, 0x4C, 0x8B, 0xC1, 0x48, 0x8B, 0xC8 };

        void Hook(std::string_view a_feature, const REL::VariantID& a_id, std::span<const std::uint8_t> a_entry, void* a_hook, std::uintptr_t& a_original)
        {
            const auto target = REL::Relocation<std::uintptr_t>{ a_id }.address();
            if (VerifySite(a_feature, target, a_entry))
                fusionframework::hooks::Install(fusionframework::hooks::Hook{ target, a_hook, reinterpret_cast<void**>(&a_original) }, a_feature);
        }
    }

    void InstallPriority()
    {
        if (const auto og = VerifiedRuntime(kPriority))
            Hook(kPriority, ids::ServingThreadProc, *og ? kThreadOg : kThreadAe, reinterpret_cast<void*>(&ServingThread), g_threadProc);
    }

    void Install()
    {
        if (const auto og = VerifiedRuntime(kQuests))
            Hook(kQuests, ids::AddQuestUpdateJob, *og ? kQuestOg : kQuestAe, reinterpret_cast<void*>(&AddQuestUpdateJob), g_addQuest);
    }

    void Apply(const Settings& a_settings)
    {
        SetPriority(a_settings.jobThreadPriority);
        if (g_addQuest && g_questsOn != a_settings.idleQuests) {
            ReportQuests();
            g_questsOn = a_settings.idleQuests;
            g_questsFrom = { g_questsAsked, g_questsIdle, 0 };
        }
    }

    void Frame()
    {
        static Clock::time_point last = Clock::now();
        const auto now = Clock::now();
        const auto before = g_priorityFrames.frames;
        g_priorityFrames.Add(std::chrono::duration<double, std::milli>(now - std::exchange(last, now)).count());
        if (g_priorityFrames.frames != before && g_priorityFrames.frames == kReportFrames)
            ReportFrames();
        // Frames without quest jobs (menus, loads) would thin out the count.
        static std::uint64_t asked = 0;
        const std::uint64_t askedNow = g_questsAsked.load(std::memory_order_relaxed);
        if (std::exchange(asked, askedNow) != askedNow && ++g_questsFrom.frames == kReportFrames)
            ReportQuests();
    }
}
