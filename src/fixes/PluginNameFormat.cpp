#include "fusionframework/Game.h"
#include "PluginNameFormat.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"

namespace fusionfixes::pluginname {
    namespace {
        constexpr std::string_view kFeature = "percent sign in a plugin name";
        constexpr std::array<std::uint8_t, 22> kEntryOg{ 0x48, 0x8B, 0xC4, 0x55, 0x48, 0x8D, 0xA8, 0x68, 0xFE, 0xFF, 0xFF, 0x48, 0x81, 0xEC, 0x90,
            0x02, 0x00, 0x00, 0x48, 0x89, 0x70, 0xE8 };
        constexpr std::array<std::uint8_t, 22> kEntryAe{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x48, 0x08, 0x55, 0x48, 0x8D, 0xA8, 0x68, 0xFE, 0xFF, 0xFF,
            0x48, 0x81, 0xEC, 0x90, 0x02, 0x00, 0x00 };
        constexpr std::uint8_t kReturn = 0xC3;
    }

    // The function reads a plugin's SEQ file into a table that nothing uses, and passes the plugin's name as the pattern of a
    // formatted text: "100% stealth.esp" makes it read an argument that is not there.
    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto entry = REL::Relocation<std::uintptr_t>{ fusionframework::ids::PluginName::LoadStartsEnabledQuests }.address();
        if (!VerifySite(kFeature, entry, *og ? kEntryOg : kEntryAe))
            return;
        if (REL::WriteSafe(entry, &kReturn, sizeof(kReturn)))
            spdlog::info("{}: SEQ files, which the game never uses, are not read", kFeature);
        else
            spdlog::error("{} unchanged: could not write the return", kFeature);
    }
}
