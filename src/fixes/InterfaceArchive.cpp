#include "fusionframework/Game.h"
#include "InterfaceArchive.h"
#include "InterfaceArchiveRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <filesystem>

namespace fusionfixes::interfacearchive
{
    namespace
    {
        constexpr std::string_view kFeature = "interface archive";
        // lea rdx, [rsp+10h]; jmp to the list walk.
        constexpr std::array<std::uint8_t, 6> kEntry{ 0x48, 0x8D, 0x54, 0x24, 0x10, 0xE9 };
        std::array<std::uintptr_t, 1> g_original{};

        // [Archive] sResourceArchiveMemoryCacheList, once, before the game registers its first archive.
        void RegisterMemoryCacheList(const char* a_list)
        {
            const std::string_view stock{ a_list };
            const auto kept = WithoutInterface(stock);
            std::error_code missing;
            const auto size = std::filesystem::file_size(std::filesystem::path{ "Data" } / kArchive, missing);
            spdlog::info("{}: {} MB stay on the disk; in memory: {} (the game's list: {})", kFeature, missing ? 0 : size / 1'000'000, kept, stock);
            reinterpret_cast<void (*)(const char*)>(g_original[0])(kept.c_str());
        }
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature)) return;
        const auto entry = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Archives::RegisterMemoryCacheList }.address();
        if (!VerifySite(kFeature, entry, kEntry)) return;
        Detour(kFeature, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&RegisterMemoryCacheList) }, g_original);
    }
}
