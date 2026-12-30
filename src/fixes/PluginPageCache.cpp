#include "fusionframework/Game.h"
#include "PluginPageCache.h"
#include "PluginPageCacheRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::pluginpages {
    namespace {
        constexpr std::string_view kFeature = "plugin page cache";
        constexpr std::string_view kSetting = "uESMPageCacheMaxPageCount:General";
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature)) return;
        const auto setting = REL::Relocation<std::uintptr_t>{ fusionframework::ids::PluginPages::MaxPageCount }.address();
        const auto* name = *reinterpret_cast<const char* const*>(setting + 8);
        if (!name || name != kSetting) {
            spdlog::warn("{} unchanged: {:X} is not {}", kFeature, setting, kSetting);
            return;
        }
        // The game reads its INI files with the present value as the default, so a line of the player's own wins either way.
        auto& pages = *reinterpret_cast<std::uint32_t*>(setting);
        const auto before = pages;
        pages = PagesFor(before);
        if (pages == before)
            spdlog::info("{} unchanged: it is already set to {} pages", kFeature, before);
        else
            spdlog::info("{}: {} pages ({:.0f} MB) instead of {} ({:.0f} MB)", kFeature, pages, Megabytes(pages), before, Megabytes(before));
    }

    std::string Use()
    {
        namespace ids = fusionframework::ids::PluginPages;
        // TESPageCache** to an object with one member, the BSFile::PageCache*.
        const auto current = REL::Relocation<std::uintptr_t>{ ids::Current }.address();
        const auto* owner = *reinterpret_cast<const std::byte* const* const*>(current);
        const auto* cache = owner ? *owner : nullptr;
        if (!cache) return std::string{ kFeature } + ": none";
        const auto pages = *reinterpret_cast<const std::uint32_t*>(cache + ids::kPageCount);
        const auto* reads = *reinterpret_cast<const ReadState* const*>(cache + ids::kReadStates);
        const auto filled = reads ? Filled({ reads, pages }) : 0;
        return std::format("{}: {} of {} pages filled, {:.0f} MB", kFeature, filled, pages, Megabytes(filled));
    }
}
