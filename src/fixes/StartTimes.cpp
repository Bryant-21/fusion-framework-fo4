#include "fusionframework/Game.h"
#include "StartTimes.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "fusionframework/Task.h"

#include <atomic>
#include <chrono>
#include <optional>
#include <utility>

namespace fusionfixes::starttimes {
    namespace {
        namespace ids = fusionframework::ids::StartTimes;
        using Clock = std::chrono::steady_clock;

        constexpr std::string_view kFeature = "start times";

        double Seconds(Clock::duration a_time) { return std::chrono::duration<double>(a_time).count(); }

        Clock::time_point g_installed;
        bool g_on = false;

        // The game calls these one after the other, on the thread that reads the plugins.
        struct Timer {
            std::array<std::uintptr_t, 1> original{};
            std::uint32_t calls = 0;
            Clock::duration time{};
        };
        Timer g_read;
        Timer g_link;
        Timer g_animations;

        template <Timer& Timed>
        std::uint64_t Time(void* a_first, void* a_second, std::uint64_t a_third)
        {
            const auto start = Clock::now();
            const auto result = reinterpret_cast<std::uint64_t (*)(void*, void*, std::uint64_t)>(Timed.original[0])(a_first, a_second, a_third);
            Timed.time += Clock::now() - start;
            ++Timed.calls;
            return result;
        }

        // One counter for all threads would slow them down, and this measures how slow it is.
        struct alignas(64) Count {
            std::atomic_uint64_t value{ 0 };
        };
        std::array<Count, 64> g_checks;

        using CheckFn = void* (*)(void*, std::int32_t, void*, void*, std::int32_t);
        CheckFn g_check = nullptr;

        void* CountCheck(void* a_object, std::int32_t a_offset, void* a_from, void* a_to, std::int32_t a_reference)
        {
            g_checks[(::GetCurrentThreadId() >> 2) % g_checks.size()].value.fetch_add(1, std::memory_order_relaxed);
            return g_check(a_object, a_offset, a_from, a_to, a_reference);
        }

        struct Moment {
            std::uint64_t checks = 0;
            Clock::time_point at = Clock::now();

            static Moment Now()
            {
                Moment now;
                for (const auto& count : g_checks)
                    now.checks += count.value.load(std::memory_order_relaxed);
                return now;
            }
        };
        std::optional<Moment> g_beforeLoad;

        void LogChecks(std::string_view a_when, const Moment& a_since)
        {
            const auto now = Moment::Now();
            const auto seconds = Seconds(now.at - a_since.at);
            spdlog::info("type checks {}: {} in {:.2f} s = {:.0f} a second", a_when, now.checks - a_since.checks, seconds,
                static_cast<double>(now.checks - a_since.checks) / seconds);
        }

        template <Timer& Timed>
        void Hook(std::string_view a_part, const REL::VariantID& a_id, std::span<const std::uint8_t> a_entry)
        {
            const auto entry = REL::Relocation<std::uintptr_t>{ a_id }.address();
            if (VerifySite(a_part, entry, a_entry))
                Detour(a_part, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&Time<Timed>) }, Timed.original);
        }

        constexpr std::array<std::uint8_t, 24> kReadOg{ 0x48, 0x89, 0x5C, 0x24, 0x18, 0x55, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48,
            0x83, 0xEC, 0x30, 0x48, 0x8B, 0xDA, 0x45, 0x0F, 0xB6 };
        constexpr std::array<std::uint8_t, 24> kReadAe{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x57, 0x41, 0x54, 0x41, 0x55,
            0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48 };
        constexpr std::array<std::uint8_t, 21> kLinkOg{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x57, 0x41, 0x56, 0x48,
            0x83, 0xEC, 0x20, 0x48, 0x8B, 0xF1 };
        constexpr std::array<std::uint8_t, 24> kLinkAe{ 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x58, 0x45, 0x33,
            0xFF, 0x48, 0x8B, 0xF9, 0x41, 0x8B, 0xEF, 0x44, 0x89 };
        constexpr std::array<std::uint8_t, 16> kAnimationsOg{ 0x40, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0xC6, 0x44, 0x24,
            0x50, 0x00 };
        constexpr std::array<std::uint8_t, 16> kAnimationsAe{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8D, 0x4C, 0x24, 0x20, 0xC6, 0x44, 0x24,
            0x50, 0x00 };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto pick = [&](std::span<const std::uint8_t> a_og, std::span<const std::uint8_t> a_ae) { return *og ? a_og : a_ae; };
        Hook<g_read>("start times: plugins", ids::ConstructObjectList, pick(kReadOg, kReadAe));
        Hook<g_link>("start times: links", ids::InitAllForms, pick(kLinkOg, kLinkAe));
        Hook<g_animations>("start times: animations", ids::PreloadAnimationData, pick(kAnimationsOg, kAnimationsAe));
        const auto game = REX::FModule::GetExecutingModule();
        const auto* library = *og ? "MSVCR110.dll" : "VCRUNTIME140.dll";
        if (auto* slot = static_cast<CheckFn*>(game.GetImportFunctionPointer("__RTDynamicCast", library))) {
            g_check = *slot;
            REL::WriteSafeData(slot, &CountCheck);
        }
        g_installed = Clock::now();
        g_on = true;
        spdlog::info("{}: measuring", kFeature);
    }

    void LogStart()
    {
        if (!g_on)
            return;
        spdlog::info("{}: {} plugins read in {:.2f} s; all records linked in {:.2f} s, {:.2f} s of it for the weapons' animations; main menu {:.2f} s after "
                     "Fusion Framework loaded",
            kFeature, g_read.calls, Seconds(g_read.time), Seconds(g_link.time), Seconds(g_animations.time), Seconds(Clock::now() - g_installed));
        if (!g_check)
            return;
        LogChecks("since the start", { 0, g_installed });
        static auto last = Moment::Now();
        // The game can get here again, after it has read all plugins anew.
        static bool ticking = false;
        if (!std::exchange(ticking, true))
            fusionframework::task::Every(std::chrono::seconds(10), {}, [] { LogChecks("while the game runs", std::exchange(last, Moment::Now())); });
    }

    void BeforeLoad()
    {
        if (g_check)
            g_beforeLoad = Moment::Now();
    }

    void AfterLoad()
    {
        if (g_beforeLoad)
            LogChecks("while a save loaded", *std::exchange(g_beforeLoad, std::nullopt));
    }
}
