#include "fusionframework/Game.h"
#include "FreezeReporter.h"

#include "fusionframework/Paths.h"
#include "fusionframework/Version.h"
#include "../GameIDs.h"
#include "FreezeReport.h"
#include "FreezeReporterRules.h"
#include "PatchRuntime.h"

#include <algorithm>
#include <filesystem>
#include <thread>

namespace fusionfixes::freezereporter {
    namespace {
        namespace ids = fusionframework::ids::FreezeReporter;

        constexpr std::string_view kFeature = "freeze reporter";
        constexpr std::wstring_view kFilePrefix = L"FusionFramework_freeze_";
        constexpr std::size_t kKeptReports = 5;

        // The game's list is sorted by id, not by address, and CommonLib's reverse search copies all of it first.
        struct Table : REL::IDDB {
            static std::span<const AddressId> Get()
            {
                static_assert(sizeof(AddressId) == sizeof(MAPPING) && offsetof(AddressId, offset) == offsetof(MAPPING, offset));
                constexpr std::span<MAPPING> (REL::IDDB::*rows)() const noexcept = &Table::get_id2offset<MAPPING>;
                const auto table = (REL::IDDB::GetSingleton()->*rows)();
                return { reinterpret_cast<const AddressId*>(table.data()), table.size() };
            }
        };

        // While the game quits, Main can go away under the watcher: a failed read says so instead of crashing.
        struct MainState {
            bool quits = true;
            HWND window = nullptr;
            std::uint32_t thread = 0;
        };

        template <class T>
        bool Read(const T* a_from, T& a_to)
        {
            return ::ReadProcessMemory(::GetCurrentProcess(), a_from, &a_to, sizeof(T), nullptr) != 0;
        }

        MainState ReadMain()
        {
            MainState state;
            const auto* main = RE::Main::GetSingleton();
            bool quits = true;
            if (main && Read(&main->quitGame, quits) && Read(reinterpret_cast<const HWND*>(&main->hwnd), state.window) && Read(&main->threadID, state.thread))
                state.quits = quits;
            return state;
        }

        // What the game asks itself before each frame, GetActiveWindow, answers only for the calling thread.
        bool Active(const MainState& a_main)
        {
            GUITHREADINFO info{ .cbSize = sizeof(info) };
            return ::GetGUIThreadInfo(a_main.thread, &info) && info.hwndActive == a_main.window;
        }

        std::vector<LockFunction> LockFunctions()
        {
            constexpr std::array<std::uint8_t, 3> toRdi{ 0x48, 0x8B, 0xF9 };
            std::vector<LockFunction> found;
            const auto add = [&](REL::VariantID a_id, std::ptrdiff_t a_site, const char* a_name) {
                const auto start = REL::Relocation<std::uintptr_t>{ a_id }.address();
                if (VerifySite(kFeature, start + a_site, toRdi))
                    found.push_back({ start, a_name });
            };
            add(RE::ID::BSSpinLock::BSReadWriteLock::lock_read, ids::kLockReadToRdi, "BSReadWriteLock::LockForRead");
            add(RE::ID::BSSpinLock::BSReadWriteLock::lock_write, ids::kLockWriteToRdi, "BSReadWriteLock::LockForWrite");
            add(RE::ID::BSSpinLock::lock, ids::kSpinLockToRdi, "BSSpinLock::Lock");
            return found;
        }

        void DeleteOldReports(const std::filesystem::path& a_folder)
        {
            std::error_code error;
            std::vector<std::filesystem::path> reports;
            for (std::filesystem::directory_iterator it(a_folder, error), end; !error && it != end; it.increment(error))
                if (it->path().filename().native().starts_with(kFilePrefix))
                    reports.push_back(it->path());
            // The date in the name sorts them.
            std::ranges::sort(reports);
            for (std::size_t i = 0; i + kKeptReports < reports.size(); ++i)
                std::filesystem::remove(reports[i], error);
        }

        void Run(std::filesystem::path a_folder, std::vector<LockFunction> a_locks, std::span<const AddressId> a_ids)
        {
            ::SetThreadDescription(::GetCurrentThread(), L"Fusion freeze reporter");
            const auto game = REX::FModule::GetExecutingModule();
            const auto gameVersion = game.GetFileVersion().string(".");
            const auto timers = REL::Relocation<std::uintptr_t>{ ids::Timers }.address();
            const auto timer = [&](std::ptrdiff_t a_offset) { return *reinterpret_cast<const volatile std::int64_t*>(timers + a_offset); };
            LARGE_INTEGER frequency{};
            ::QueryPerformanceFrequency(&frequency);
            Reporter reporter;
            Watch watch;
            for (;; ::Sleep(1000)) {
                const auto main = ReadMain();
                if (main.quits)
                    return;
                LARGE_INTEGER now{};
                ::QueryPerformanceCounter(&now);
                const auto freeze = watch.Look({ static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart), timer(0),
                    timer(ids::kPictureTimer), Active(main), ::IsDebuggerPresent() != FALSE });
                if (!freeze)
                    continue;
                SYSTEMTIME date{};
                ::GetLocalTime(&date);
                std::array<char, 512> about{};
                std::format_to_n(about.data(), about.size() - 1,
                    "Fallout 4 {} with Fusion Framework {}.{}.{} stopped for {:.0f} seconds{}.\r\n"
                    "Each thread's calls, the newest first. If nothing follows, the game stopped while it loaded a DLL.\r\n",
                    gameVersion, FUSIONFRAMEWORK_VERSION_MAJOR, FUSIONFRAMEWORK_VERSION_MINOR, FUSIONFRAMEWORK_VERSION_PATCH, freeze->seconds,
                    freeze->loading ? " on a loading screen" : "");
                std::array<wchar_t, 1024> path{};
                std::format_to_n(path.data(), path.size() - 1, L"{}\\{}{:04}-{:02}-{:02}_{:02}-{:02}-{:02}.txt", a_folder.native(), kFilePrefix,
                    date.wYear, date.wMonth, date.wDay, date.wHour, date.wMinute, date.wSecond);
                const bool written = reporter.Write(path.data(), { main.thread, about.data(), a_locks, game.GetBaseAddress(), a_ids });
                if (written)
                    spdlog::warn("The game stopped for {:.0f} seconds; what its threads did is in {}{:04}-{:02}-{:02}_{:02}-{:02}-{:02}.txt", freeze->seconds,
                        "FusionFramework_freeze_", date.wYear, date.wMonth, date.wDay, date.wHour, date.wMinute, date.wSecond);
                else
                    spdlog::warn("The game stopped for {:.0f} seconds; no report could be written", freeze->seconds);
                DeleteOldReports(a_folder);
            }
        }
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature))
            return;
        std::thread(Run, fusionframework::paths::LogDir(), LockFunctions(), Table::Get()).detach();
        spdlog::info("{}: watching", kFeature);
    }
}
