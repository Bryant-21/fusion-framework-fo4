#include "fusionframework/Game.h"
#include "InputPolling.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "EngineErrors.h"
#include "FixSettings.h"
#include "InputPollingRules.h"
#include "JobThreads.h"
#include "PatchRuntime.h"
#include "SoundDelay.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <mutex>
#include <utility>

namespace fusionfixes::inputpolling {
    namespace {
        namespace ids = fusionframework::ids::Input;
        using Clock = std::chrono::steady_clock;
        using Milliseconds = std::chrono::duration<double, std::milli>;

        constexpr std::string_view kSearchFeature = "controller search";
        constexpr std::string_view kTapsFeature = "key taps";

        std::array<std::uintptr_t, 1> g_search{};
        std::array<std::uintptr_t, 4> g_taps{};
        std::atomic_bool g_searchLess{ false };
        std::atomic_bool g_keepTaps{ false };

        struct Searches {
            std::uint32_t asked = 0;
            std::uint32_t made = 0;
            Milliseconds total{};
            Milliseconds longest{};
        };
        Searches g_searches;  // the polling thread's

        void LogSearches(bool a_less)
        {
            if (g_searches.asked == 0)
                return;
            spdlog::info("{} ({}): {} of {} searches made, {:.2f} ms in all, longest {:.2f} ms", kSearchFeature, a_less ? "once a second" : "every frame",
                g_searches.made, g_searches.asked, g_searches.total.count(), g_searches.longest.count());
        }

        // Asks Windows about all four controllers, which is slow for one that is not there. The game does so on every poll
        // without a controller.
        void FindConnectedGamepad(std::byte* a_handler)
        {
            static Clock::time_point last{};
            const bool less = g_searchLess;
            const auto now = Clock::now();
            const auto controller = *reinterpret_cast<const std::int32_t*>(a_handler + ids::kDeviceId);
            if (++g_searches.asked == 1000 && less)
                LogSearches(less);
            if (less && !SearchDue(controller, now - last))
                return;
            last = now;
            reinterpret_cast<void (*)(std::byte*)>(g_search[0])(a_handler);
            const Milliseconds took = Clock::now() - now;
            ++g_searches.made;
            g_searches.total += took;
            g_searches.longest = std::max(g_searches.longest, took);
        }

        struct Keyboard {
            static constexpr std::size_t kKeys = 256;
            static constexpr std::ptrdiff_t kDown = ids::kKeysDown;

            static std::bitset<kKeys> Read(const std::byte* a_keys)
            {
                std::bitset<kKeys> keys;
                for (std::size_t i = 0; i < kKeys; ++i)
                    keys[i] = a_keys[i] != std::byte{};
                return keys;
            }

            static void Write(std::byte* a_keys, const std::bitset<kKeys>& a_down)
            {
                for (std::size_t i = 0; i < kKeys; ++i)
                    a_keys[i] = static_cast<std::byte>(a_down[i]);
            }
        };

        struct Mouse {
            static constexpr std::size_t kKeys = 8;
            static constexpr std::ptrdiff_t kDown = ids::kButtonsDown;

            static std::bitset<kKeys> Read(const std::byte* a_buttons) { return std::to_integer<unsigned>(*a_buttons); }
            static void Write(std::byte* a_buttons, const std::bitset<kKeys>& a_down) { *a_buttons = static_cast<std::byte>(a_down.to_ulong()); }
        };

        // Windows' reports arrive on the main thread, the job threads' end step polls.
        std::mutex g_tapsLock;
        template <class Device>
        TapKeeper<Device::kKeys> g_keeper;

        void LogTaps()
        {
            spdlog::info("{}: {} keys and {} mouse buttons pressed and released between two polls were kept", kTapsFeature,
                g_keeper<Keyboard>.Kept(), g_keeper<Mouse>.Kept());
        }

        template <class Device>
        void Report(std::uintptr_t a_original, std::byte* a_device, const RAWINPUT* a_report)
        {
            const auto original = reinterpret_cast<void (*)(std::byte*, const RAWINPUT*)>(a_original);
            if (!g_keepTaps)
                return original(a_device, a_report);
            const std::scoped_lock lock{ g_tapsLock };
            auto& keeper = g_keeper<Device>;
            auto* down = a_device + Device::kDown;
            const auto kept = keeper.Kept();
            const auto before = keeper.BeforeReport(Device::Read(down));
            Device::Write(down, before);
            original(a_device, a_report);
            Device::Write(down, keeper.AfterReport(Device::Read(a_device + ids::kPolledKeys), before, Device::Read(down)));
            if (kept == 0 && keeper.Kept() != 0)
                LogTaps();
        }

        template <class Device>
        void Poll(std::uintptr_t a_original, std::byte* a_device, float a_delta)
        {
            const std::scoped_lock lock{ g_tapsLock };
            reinterpret_cast<void (*)(std::byte*, float)>(a_original)(a_device, a_delta);
            auto* down = a_device + Device::kDown;
            if (g_keeper<Device>.Holding())
                Device::Write(down, g_keeper<Device>.AfterPoll(Device::Read(down)));
        }

        void ApplySettings()
        {
            static auto seen = std::numeric_limits<std::uint64_t>::max();
            const auto revision = fusionframework::config::Revision();
            if (std::exchange(seen, revision) == revision)
                return;
            const auto settings = ReadSettings(*fusionframework::FrameworkToml().LoadShared());
            if (const bool less = g_searchLess.exchange(settings.padSearch); less != settings.padSearch) {
                LogSearches(less);
                g_searches = {};
            }
            if (g_keepTaps.exchange(settings.keyTaps) && !settings.keyTaps) {
                const std::scoped_lock lock{ g_tapsLock };
                LogTaps();
            }
            sounddelay::Apply(settings.soundDelay);
            engineerrors::Apply(settings);
            jobthreads::Apply(settings);
        }

        void KeyboardReport(std::byte* a_device, const RAWINPUT* a_report) { Report<Keyboard>(g_taps[0], a_device, a_report); }

        void KeyboardPoll(std::byte* a_device, float a_delta)
        {
            ApplySettings();
            jobthreads::Frame();
            Poll<Keyboard>(g_taps[1], a_device, a_delta);
        }

        void MouseReport(std::byte* a_device, const RAWINPUT* a_report)
        {
            if (a_report->data.mouse.usButtonFlags == 0)
                return reinterpret_cast<void (*)(std::byte*, const RAWINPUT*)>(g_taps[2])(a_device, a_report);
            Report<Mouse>(g_taps[2], a_device, a_report);
        }

        void MousePoll(std::byte* a_device, float a_delta) { Poll<Mouse>(g_taps[3], a_device, a_delta); }

        using Entry = std::array<std::uint8_t, 24>;
        constexpr Entry kSearchOg{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x54, 0x41, 0x56 };
        constexpr Entry kSearchAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83 };
        // The order of g_taps.
        constexpr std::array<Entry, 4> kTapsOg{ {
            { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB7, 0x5A, 0x1E, 0x0F, 0xB7, 0x72, 0x1A, 0x48 },
            { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x33, 0xFF, 0x0F, 0x29, 0x74, 0x24, 0x30, 0x48, 0x8B },
            { 0xF6, 0x42, 0x1C, 0x01, 0x74, 0x04, 0x80, 0x49, 0x71, 0x01, 0xF6, 0x42, 0x1C, 0x02, 0x74, 0x04, 0x80, 0x61, 0x71, 0xFE, 0xF6, 0x42, 0x1C, 0x04 },
            { 0x48, 0x89, 0x6C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x50, 0x44, 0x8B, 0x41, 0x74, 0x48, 0x89, 0x5C, 0x24, 0x60, 0x48, 0x89, 0x74, 0x24, 0x68 },
        } };
        constexpr std::array<Entry, 4> kTapsAe{ {
            { 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x0F, 0xB7, 0x5A, 0x1E, 0x48, 0x8B, 0xE9, 0x0F, 0xB7 },
            { 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83 },
            { 0x0F, 0xB7, 0x42, 0x1C, 0xA8, 0x01, 0x74, 0x08, 0x80, 0x49, 0x71, 0x01, 0x0F, 0xB7, 0x42, 0x1C, 0xA8, 0x02, 0x74, 0x08, 0x80, 0x61, 0x71, 0xFE },
            { 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x41, 0x56, 0x48, 0x83, 0xEC, 0x50, 0x44, 0x8B, 0x41, 0x74, 0x48, 0x8B, 0xF9, 0x48 },
        } };

        template <std::size_t N>
        bool Hook(std::string_view a_feature, const std::array<REL::VariantID, N>& a_ids, const std::array<Entry, N>& a_entries,
            const std::array<std::uintptr_t, N>& a_hooks, std::array<std::uintptr_t, N>& a_original)
        {
            std::array<std::uintptr_t, N> targets{};
            for (std::size_t i = 0; i < N; ++i) {
                targets[i] = REL::Relocation<std::uintptr_t>{ a_ids[i] }.address();
                if (!VerifySite(a_feature, targets[i], a_entries[i]))
                    return false;
            }
            return Detour(a_feature, targets, a_hooks, a_original);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("input polling");
        if (!og)
            return;
        ApplySettings();
        if (Hook(kSearchFeature, std::array{ ids::FindConnectedGamepad }, std::array<Entry, 1>{ *og ? kSearchOg : kSearchAe },
                std::array{ reinterpret_cast<std::uintptr_t>(&FindConnectedGamepad) }, g_search))
            spdlog::info("{}: {} while no controller is connected", kSearchFeature, g_searchLess ? "once a second" : "every frame, as the game does");
        if (Hook(kTapsFeature, std::array{ ids::KeyboardReport, ids::KeyboardPoll, ids::MouseReport, ids::MousePoll }, *og ? kTapsOg : kTapsAe,
                std::array{ reinterpret_cast<std::uintptr_t>(&KeyboardReport), reinterpret_cast<std::uintptr_t>(&KeyboardPoll),
                    reinterpret_cast<std::uintptr_t>(&MouseReport), reinterpret_cast<std::uintptr_t>(&MousePoll) },
                g_taps))
            spdlog::info("{}: short ones are {}", kTapsFeature, g_keepTaps ? "kept" : "lost, as in the game");
        else
            spdlog::warn("[Fixes] the switches that act at once need a restart to change");
    }
}
