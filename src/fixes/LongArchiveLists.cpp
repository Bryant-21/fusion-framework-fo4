#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "LongArchiveLists.h"
#include "LongArchiveListsRules.h"
#include "PatchRuntime.h"

namespace fusionfixes::longarchivelists {
    namespace {
        constexpr std::string_view kFeature = "long archive lists";
        bool g_installed = false;
        std::uint32_t g_longest = 0;
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto& call = *og ? kCallOg : kCallNew;
        const auto function = REL::Relocation<std::uintptr_t>{ fusionframework::ids::IniSettings::ReadSetting }.address();
        if (!VerifySite(kFeature, function + call.buffer, kBufferBytes) || !VerifySite(kFeature, function + call.size, kSizeBytes))
            return;
        if (!REL::WriteSafeData(function + call.size + kSizeValue, kBufferSize)) {
            spdlog::error("{} not installed: could not write the size", kFeature);
            return;
        }
        g_installed = true;
        spdlog::info("{}: INI texts are read up to {} characters", kFeature, kBufferSize - 1);
    }

    void LogLists()
    {
        auto* ini = RE::INISettingCollection::GetSingleton();
        if (!ini)
            return;
        for (const auto* setting : ini->settings) {
            if (!setting || setting->GetType() != RE::Setting::SETTING_TYPE::kString)
                continue;
            const auto length = setting->GetString().size();
            if (setting->GetKey().ends_with(":Archive"))
                g_longest = std::max(g_longest, static_cast<std::uint32_t>(length));
            if (!g_installed)
                continue;
            if (const auto fit = Fits(length); fit == Fit::kCut)
                spdlog::error("{}: {} is longer than {} characters, its last entries are lost. Shorten it.", kFeature, setting->GetKey(), kBufferSize - 1);
            else if (fit == Fit::kFix)
                spdlog::info("{}: {} has {} characters", kFeature, setting->GetKey(), length);
        }
    }

    std::uint32_t Longest()
    {
        return g_longest;
    }

    std::uint32_t Limit()
    {
        return (g_installed ? kBufferSize : kGameSize) - 1;
    }
}
