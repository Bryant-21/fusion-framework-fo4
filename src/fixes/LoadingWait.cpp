#include "fusionframework/Game.h"
#include "LoadingWait.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "FixSettings.h"
#include "LoadingWaitRules.h"
#include "PatchRuntime.h"

#include <REL/Trampoline.h>

#include <atomic>
#include <intrin.h>
#include <limits>
#include <utility>

namespace fusionfixes::loadingwait {
    namespace {
        namespace ids = fusionframework::ids::LoadingWait;
        using Clock = std::chrono::steady_clock;

        constexpr std::string_view kFeature = "loading wait";
        constexpr std::string_view kDataFeature = "loading wait for the game data";

        // The order of the hooks in Install.
        std::array<std::uintptr_t, 3> g_jobs{};
        std::array<std::uintptr_t, 1> g_data{};
        REL::Trampoline g_trampoline{ "FusionFixes_LoadingWait" };
        const void* g_playerList = nullptr;
        const void* g_saveList = nullptr;
        std::byte* const* g_dataThread = nullptr;
        DWORD g_mainThread = 0;
        HANDLE g_jobDone = nullptr;
        // Changes only while no job runs: a job that ends must find what the wait for it began with.
        std::atomic_bool g_on{ false };

        // The main thread's.
        struct Wait {
            Clock::time_point start;
            std::uint64_t clock = 0;
            std::uint64_t ran = 0;
            std::uint32_t turns = 0;

            static std::uint64_t Ran()
            {
                ULONG64 cycles = 0;
                ::QueryThreadCycleTime(::GetCurrentThread(), &cycles);
                return cycles;
            }

            [[nodiscard]] Clock::duration Turn()
            {
                const auto now = Clock::now();
                if (turns++ == 0) {
                    start = now;
                    clock = __rdtsc();
                    ran = Ran();
                }
                return now - start;
            }

            void End(std::string_view a_what)
            {
                if (turns == 0)
                    return;
                const auto waited = Clock::now() - start;
                if (WorthALine(waited))
                    spdlog::info("{} ({}): {:.1f} ms for {}, {} turns, the main thread ran {:.0f}% of it", kFeature, g_on ? "asleep" : "as the game does",
                        std::chrono::duration<double, std::milli>(waited).count(), a_what, turns,
                        100.0 * static_cast<double>(Ran() - ran) / static_cast<double>(std::max<std::uint64_t>(__rdtsc() - clock, 1)));
                turns = 0;
            }
        };
        Wait g_jobWait;
        Wait g_dataWait;

        void ApplySettings()
        {
            static auto seen = std::numeric_limits<std::uint64_t>::max();
            const auto revision = fusionframework::config::Revision();
            if (std::exchange(seen, revision) == revision)
                return;
            const bool on = ReadSettings(*fusionframework::FrameworkToml().LoadShared()).loadingWait;
            if (g_on.exchange(on) != on)
                spdlog::info("{}: the main thread {}", kFeature, on ? "sleeps until the job is done or a message comes" : "waits as the game does");
        }

        // The game asks this in a loop, with nothing but its window messages in between.
        bool TryWait(void* a_list)
        {
            const auto original = reinterpret_cast<bool (*)(void*)>(g_jobs[0]);
            bool done = original(a_list);
            if ((a_list != g_playerList && a_list != g_saveList) || ::GetCurrentThreadId() != g_mainThread)
                return done;
            if (!done && SleepDue(g_on, g_jobWait.Turn())) {
                SleepUntilDoneOrMessage(g_jobDone);
                done = original(a_list);
            }
            if (done) {
                g_jobWait.End(a_list == g_playerList ? "placing the player" : "a saved game");
                if (g_on)
                    ::ResetEvent(g_jobDone);
                ApplySettings();
            }
            return done;
        }

        template <std::size_t Index>
        void Job(void* a_data)
        {
            reinterpret_cast<void (*)(void*)>(g_jobs[Index])(a_data);
            if (g_on)
                ::SetEvent(g_jobDone);
        }

        // Replaces the loop's Sleep(0).
        void WINAPI DataTurn(DWORD a_milliseconds)
        {
            const auto waited = g_dataWait.Turn();
            if (const auto* thread = *g_dataThread; thread && SleepDue(g_on, waited))
                SleepUntilDoneOrMessage(*reinterpret_cast<const HANDLE*>(thread + ids::kDataThreadDone));
            else
                ::Sleep(a_milliseconds);
        }

        bool WaitForData()
        {
            ApplySettings();
            const bool result = reinterpret_cast<bool (*)()>(g_data[0])();
            g_dataWait.End("the game data");
            return result;
        }

        constexpr std::array<std::uint8_t, 11> kTryWaitOg{ 0x48, 0x8B, 0x09, 0x48, 0x85, 0xC9, 0x0F, 0x85, 0xC4, 0x3B, 0x00 };
        constexpr std::array<std::uint8_t, 14> kTryWaitAe{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x19, 0x48, 0x85, 0xDB, 0x0F, 0x84 };
        constexpr std::array<std::uint8_t, 12> kPlacePlayer{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x0D };
        constexpr std::array<std::uint8_t, 10> kLoadSave{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x0F, 0xB6, 0x41, 0x19 };
        constexpr std::array<std::uint8_t, 7> kWaitForData{ 0x48, 0x83, 0xEC, 0x68, 0x48, 0x8B, 0x05 };
        // mov rcx, [rax+50h]; xor edx, edx; call [WaitForSingleObject]
        constexpr std::array<std::uint8_t, 8> kAskThread{ 0x48, 0x8B, 0x48, 0x50, 0x33, 0xD2, 0xFF, 0x15 };
        // xor ecx, ecx; call [Sleep]
        constexpr std::array<std::uint8_t, 4> kSleepZero{ 0x33, 0xC9, 0xFF, 0x15 };

        void InstallJobs(bool a_og)
        {
            const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::TryWait }.address(), REL::Relocation<std::uintptr_t>{ ids::PlacePlayerJob }.address(),
                REL::Relocation<std::uintptr_t>{ ids::LoadSaveJob }.address() };
            const std::span<const std::uint8_t> tryWait = a_og ? std::span<const std::uint8_t>{ kTryWaitOg } : std::span<const std::uint8_t>{ kTryWaitAe };
            if (!VerifySite(kFeature, targets[0], tryWait) || !VerifySite(kFeature, targets[1], kPlacePlayer) || !VerifySite(kFeature, targets[2], kLoadSave))
                return;
            g_playerList = reinterpret_cast<const void*>(REL::Relocation<std::uintptr_t>{ ids::PlacePlayerList }.address());
            g_saveList = reinterpret_cast<const void*>(REL::Relocation<std::uintptr_t>{ ids::LoadSaveList }.address());
            if (Detour(kFeature, targets,
                    std::array{ reinterpret_cast<std::uintptr_t>(&TryWait), reinterpret_cast<std::uintptr_t>(&Job<1>), reinterpret_cast<std::uintptr_t>(&Job<2>) }, g_jobs))
                spdlog::info("{}: the waits for the player and for saved games are timed; the main thread {}", kFeature, g_on ? "sleeps in them" : "asks without a pause, as in the game");
        }

        void InstallData()
        {
            const auto wait = REL::Relocation<std::uintptr_t>{ ids::WaitForData }.address();
            if (!VerifySite(kDataFeature, wait, kWaitForData) || !VerifySite(kDataFeature, wait + ids::kAskThread, kAskThread) ||
                !VerifySite(kDataFeature, wait + ids::kSleepZero, kSleepZero))
                return;
            std::int32_t toThread = 0;
            std::memcpy(&toThread, reinterpret_cast<const void*>(wait + kWaitForData.size()), sizeof(toThread));
            g_dataThread = reinterpret_cast<std::byte* const*>(wait + kWaitForData.size() + sizeof(toThread) + toThread);
            if (!Detour(kDataFeature, std::array{ wait }, std::array{ reinterpret_cast<std::uintptr_t>(&WaitForData) }, g_data))
                return;
            g_trampoline.create(16);
            g_trampoline.write_call<6>(wait + ids::kSleepZero + 2, &DataTurn);
            spdlog::info("{}: timed", kDataFeature);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        g_jobDone = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!g_jobDone) {
            spdlog::error("{} unchanged: Windows error {}", kFeature, ::GetLastError());
            return;
        }
        g_mainThread = ::GetCurrentThreadId();
        ApplySettings();
        InstallJobs(*og);
        InstallData();
    }
}
