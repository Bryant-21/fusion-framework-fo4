#include "fusionframework/Game.h"

#include "SilentExits.h"
#include "SilentExitsRules.h"
#include "fusionframework/Log.h"

#include <array>
#include <atomic>
#include <csignal>

// Some errors end the game without an exception, so no crash logger sees them: a text that does not fit its buffer (the C
// library's invalid parameter check), a call of a pure virtual function, and abort(). This writes where it happened and then
// lets the game end the way it does alone.
namespace fusionfixes::silentexits {
    namespace {
        using InvalidParameter = void(__cdecl*)(const wchar_t*, const wchar_t*, const wchar_t*, unsigned, std::uintptr_t);
        using PureCall = void(__cdecl*)();
        using Signal = void(__cdecl*)(int);

        // A plugin's own handler can let the game go on, over and over.
        constexpr int kMostReports = 20;

        HANDLE g_log = INVALID_HANDLE_VALUE;
        std::uintptr_t g_game = 0;
        // Their frames only say how the error was found.
        std::array<std::uintptr_t, 4> g_plumbing{};
        std::atomic_int g_reports = 0;
        std::atomic_flag g_writing;
        std::atomic_bool g_ending = false;

        InvalidParameter g_nextInvalidParameter = nullptr;
        InvalidParameter g_endInvalidParameter = nullptr;
        // The game calls the one of vcruntime140 on 1.10.984 and later, other plugins may use the one of ucrtbase.
        std::array<PureCall, 2> g_nextPureCall{};
        Signal g_nextAbort = nullptr;
        PureCall g_abort = nullptr;

        void Write(std::string_view a_text)
        {
            DWORD written = 0;
            ::WriteFile(g_log, a_text.data(), static_cast<DWORD>(a_text.size()), &written, nullptr);
        }

        template <std::size_t N>
        void Name(Line<N>& a_line, std::uintptr_t a_address)
        {
            void* base = nullptr;
            ::RtlPcToFileHeader(reinterpret_cast<void*>(a_address), &base);
            const auto module = reinterpret_cast<std::uintptr_t>(base);
            if (!module) {
                a_line.Hex(a_address);
                return;
            }
            const auto* headers = reinterpret_cast<const IMAGE_NT_HEADERS64*>(module + reinterpret_cast<const IMAGE_DOS_HEADER*>(module)->e_lfanew);
            const auto name = module == g_game ? std::string_view{ "Fallout4.exe" } : ImageName({ static_cast<const std::uint8_t*>(base), headers->OptionalHeader.SizeOfImage });
            (a_line << (name.empty() ? "unnamed module" : name) << "+").Hex(a_address - module);
        }

        bool IsPlumbing(std::uintptr_t a_address)
        {
            void* base = nullptr;
            ::RtlPcToFileHeader(reinterpret_cast<void*>(a_address), &base);
            return std::ranges::contains(g_plumbing, reinterpret_cast<std::uintptr_t>(base));
        }

        void Report(std::string_view a_what)
        {
            if (g_ending || g_writing.test_and_set())
                return;
            if (g_reports++ < kMostReports) {
                std::array<void*, 32> stack{};
                const std::span frames{ stack.data(), ::RtlCaptureStackBackTrace(0, static_cast<DWORD>(stack.size()), stack.data(), nullptr) };
                std::size_t first = 0;
                while (first < frames.size() && IsPlumbing(reinterpret_cast<std::uintptr_t>(frames[first])))
                    ++first;
                Line<2048> line;
                line << "\r\n[silent exit] " << a_what << " in ";
                if (first < frames.size())
                    Name(line, reinterpret_cast<std::uintptr_t>(frames[first]));
                else
                    line << "an unknown place";
                line << ". This ends the game without a crash log. Calls, the newest first:";
                for (std::size_t i = first; i < frames.size() && i < first + 16; ++i)
                    Name(line << "\r\n    ", reinterpret_cast<std::uintptr_t>(frames[i]));
                line << "\r\n";
                Write(line.View());
            }
            g_writing.clear();
        }

        void __cdecl OnInvalidParameter(const wchar_t* a_expression, const wchar_t* a_function, const wchar_t* a_file, unsigned a_line, std::uintptr_t a_reserved)
        {
            Report("A text or number that the C library does not accept, such as a text too long for its buffer,");
            if (g_nextInvalidParameter)
                return g_nextInvalidParameter(a_expression, a_function, a_file, a_line, a_reserved);
            g_endInvalidParameter(a_expression, a_function, a_file, a_line, a_reserved);
        }

        // After a pure call the C library calls abort().
        template <std::size_t I>
        void __cdecl OnPureCall()
        {
            Report("A call of a function that an object no longer has (pure virtual call)");
            if (g_nextPureCall[I])
                g_nextPureCall[I]();
            g_ending = true;
        }

        void __cdecl OnAbort(int a_signal)
        {
            Report("A call of abort()");
            if (g_nextAbort == SIG_IGN)
                return;
            if (g_nextAbort != SIG_DFL)
                return g_nextAbort(a_signal);
            // The C library took this handler out before it called it, so this ends the game as if there had been none.
            g_ending = true;
            g_abort();
        }

        template <class T>
        T Export(HMODULE a_module, const char* a_name)
        {
            return a_module ? reinterpret_cast<T>(::GetProcAddress(a_module, a_name)) : nullptr;
        }
    }

    void Install()
    {
        // The C library the game itself uses; most plugins share it on 1.10.984 and later.
        const bool og = REX::FModule::IsRuntimeOG();
        const auto library = ::GetModuleHandleW(og ? L"msvcr110.dll" : L"ucrtbase.dll");
        const auto runtime = og ? nullptr : ::GetModuleHandleW(L"vcruntime140.dll");
        using SetInvalidParameter = InvalidParameter(__cdecl*)(InvalidParameter);
        using SetPureCall = PureCall(__cdecl*)(PureCall);
        using SetSignal = Signal(__cdecl*)(int, Signal);
        const auto setInvalidParameter = Export<SetInvalidParameter>(library, "_set_invalid_parameter_handler");
        const auto setSignal = Export<SetSignal>(library, "signal");
        g_endInvalidParameter = Export<InvalidParameter>(library, "_invoke_watson");
        g_abort = Export<PureCall>(library, "abort");
        if (!setInvalidParameter || !setSignal || !g_endInvalidParameter || !g_abort) {
            spdlog::warn("silent exits: the game's C library was not found; nothing is watched");
            return;
        }
        g_log = ::CreateFileW(fusionframework::log::FilePath("FusionFramework").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (g_log == INVALID_HANDLE_VALUE) {
            spdlog::warn("silent exits: the log cannot be opened a second time; nothing is watched");
            return;
        }
        HMODULE self = nullptr;
        ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&Install), &self);
        g_game = REX::FModule::GetExecutingModule().GetBaseAddress();
        g_plumbing = { reinterpret_cast<std::uintptr_t>(self), reinterpret_cast<std::uintptr_t>(library), reinterpret_cast<std::uintptr_t>(runtime),
            reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(L"ntdll.dll")) };
        // Its first use can load a DLL, which must not happen in a broken process.
        void* unused = nullptr;
        ::RtlCaptureStackBackTrace(0, 1, &unused, nullptr);

        g_nextInvalidParameter = setInvalidParameter(&OnInvalidParameter);
        if (const auto set = Export<SetPureCall>(library, "_set_purecall_handler"))
            g_nextPureCall[0] = set(&OnPureCall<0>);
        if (const auto set = Export<SetPureCall>(runtime, "_set_purecall_handler"))
            g_nextPureCall[1] = set(&OnPureCall<1>);
        g_nextAbort = setSignal(SIGABRT, &OnAbort);
        if (g_nextAbort == SIG_ERR)
            g_nextAbort = SIG_DFL;
        spdlog::info("silent exits: errors that end the game without a crash log are written here");
    }
}
