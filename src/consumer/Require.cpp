// Compiled into every plugin that links the Fusion DLLs (fusionframework_use()), never into a DLL's exports.
#include "fusionframework/Game.h"
#include "fusionframework/Require.h"

#include <delayimp.h>

#include <atomic>
#include <filesystem>
#include <format>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace fusionframework::require {
namespace {
std::filesystem::path OwnDirectory()
{
    HMODULE self{};
    ::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         reinterpret_cast<LPCWSTR>(&OwnDirectory), &self);
    wchar_t buffer[MAX_PATH]{};
    const auto length = ::GetModuleFileNameW(self, buffer, MAX_PATH);
    return std::filesystem::path(buffer, buffer + length).parent_path();
}

bool IsFusionDll(const char* name)
{
    return _stricmp(name, "FusionFramework.dll") == 0;
}

HMODULE Load(const char* file)
{
    if (auto* loaded = ::GetModuleHandleA(file)) return loaded;
    return ::LoadLibraryW((OwnDirectory() / file).c_str());
}

// A delay-loaded function the DLL lacks crashes the game at its first call, so look for all of them up front.
const char* MissingImport(const char* file, HMODULE module)
{
    const auto* base = reinterpret_cast<const std::byte*>(&__ImageBase);
    const auto& nt = *reinterpret_cast<const IMAGE_NT_HEADERS*>(base + __ImageBase.e_lfanew);
    const auto& directory = nt.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DELAY_IMPORT];
    if (!directory.VirtualAddress) return nullptr;
    for (auto* dll = reinterpret_cast<const ImgDelayDescr*>(base + directory.VirtualAddress); dll->rvaDLLName; ++dll) {
        if (_stricmp(reinterpret_cast<const char*>(base + dll->rvaDLLName), file) != 0) continue;
        for (auto* thunk = reinterpret_cast<const IMAGE_THUNK_DATA*>(base + dll->rvaINT); thunk->u1.AddressOfData; ++thunk) {
            if (IMAGE_SNAP_BY_ORDINAL(thunk->u1.Ordinal)) continue;
            const auto* name = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + thunk->u1.AddressOfData)->Name;
            if (!::GetProcAddress(module, name)) return name;
        }
    }
    return nullptr;
}

std::string Format(std::uint32_t version)
{
    return std::format("{}.{}.{}", version >> 20, (version >> 10) & 0x3FF, version & 0x3FF);
}

std::string& Notice()
{
    static std::string notice;
    return notice;
}

class DismissCallback final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t) override {}
};

void ShowNotice(F4SE::MessagingInterface::Message* message)
{
    static std::atomic_bool shown;
    if (message->type != F4SE::MessagingInterface::kPostLoadGame && message->type != F4SE::MessagingInterface::kNewGame) return;
    if (shown.exchange(true)) return;
    const auto show = [] {
        if (auto* manager = RE::MessageMenuManager::GetSingleton())
            manager->Create("", Notice().c_str(), new DismissCallback, RE::WARNING_TYPES::kDefault, "OK");
        else
            RE::SendHUDMessage::ShowHUDMessage(Notice().c_str(), nullptr, false, true);
    };
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask(show);
    else show();
}

// Data/F4SE/Plugins is not on the loader's search path, so delay-loaded Fusion DLLs resolve from beside the plugin.
FARPROC WINAPI DelayLoadHook(unsigned notify, PDelayLoadInfo info)
{
    if (notify != dliNotePreLoadLibrary || !info || !IsFusionDll(info->szDll)) return nullptr;
    return reinterpret_cast<FARPROC>(Load(info->szDll));
}
}

std::string Check(std::string_view plugin, std::initializer_list<Dll> dlls)
{
    std::string notice;
    for (const auto& dll : dlls) {
        std::string problem;
        // A plugin that also works with Framework 1.x asks the export those releases have.
        const auto* versionExport = IsFusionDll(dll.file) && dll.version >> 20 < 2 ? "FusionFramework_Version" : dll.versionExport;
        if (auto* module = Load(dll.file); !module) {
            problem = std::format("{} needs {} {} or newer, which is not installed.", plugin, dll.download, Format(dll.version));
        } else if (auto* version = reinterpret_cast<std::uint32_t (*)()>(::GetProcAddress(module, versionExport)); !version) {
            problem = std::format("{} needs {} {} or newer; update {}.", plugin, dll.download, Format(dll.version), dll.download);
        } else if (const auto installed = version(); (installed >> 20) > (dll.version >> 20)) {
            problem = std::format("{} was built for {} {}, but {} is installed; update {}.", plugin, dll.download,
                                  Format(dll.version), Format(installed), plugin);
        } else if ((installed >> 10) < (dll.version >> 10)) {  // patch releases add no exports; MissingImport still checks
            problem = std::format("{} needs {} {} or newer, but {} is installed; update {}.", plugin, dll.download,
                                  Format(dll.version), Format(installed), dll.download);
        } else if (const auto layout = dll.layoutExport ? ::GetProcAddress(module, dll.layoutExport) : nullptr;
                   !LayoutMatches(dll, reinterpret_cast<std::uint32_t (*)()>(layout))) {
            problem = std::format("{} and the installed {} {} are from different builds; install the {} released with {}.",
                                  plugin, dll.download, Format(installed), dll.download, plugin);
        } else if (const auto* missing = MissingImport(dll.file, module)) {
            spdlog::error("{} has no {}", dll.file, missing);
            problem = std::format("{} does not work with the installed {} {}; update both.", plugin, dll.download, Format(installed));
        }
        if (problem.empty()) continue;
        spdlog::error("{}", problem);
        if (!notice.empty()) notice += ' ';
        notice += problem;
    }
    if (!notice.empty()) {
        Notice() = notice;
        if (const auto* messaging = F4SE::GetMessagingInterface()) messaging->RegisterListener(ShowNotice);
    }
    return notice;
}
}

extern "C" const PfnDliHook __pfnDliNotifyHook2 = fusionframework::require::DelayLoadHook;
