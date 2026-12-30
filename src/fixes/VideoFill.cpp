#include "fusionframework/Game.h"

#include "PatchRuntime.h"
#include "VideoFill.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <cstdint>

namespace fusionfixes::videofill {
    namespace {
        // The game fits a video to the screen's height (or width, as the video asks) and centres it along the other side only.
        constexpr std::array<std::uint8_t, 10> kScaleEntry{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20 };
        constexpr std::array<std::uint8_t, 11> kOffsetEntry{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x0F, 0x29, 0x74, 0x24, 0x20 };

        using Scale_t = float (*)(void*, std::uint32_t, std::uint32_t, bool);
        using Offset_t = float (*)(void*, float, std::uint32_t, bool);
        Scale_t g_scale = nullptr;
        Offset_t g_xOffset = nullptr;
        Offset_t g_yOffset = nullptr;

        float Scale(void* a_player, std::uint32_t a_width, std::uint32_t a_height, bool)
        {
            return std::max(g_scale(a_player, a_width, a_height, true), g_scale(a_player, a_width, a_height, false));
        }

        float XOffset(void* a_player, float a_scale, std::uint32_t a_width, bool) { return g_xOffset(a_player, a_scale, a_width, false); }
        float YOffset(void* a_player, float a_scale, std::uint32_t a_height, bool) { return g_yOffset(a_player, a_scale, a_height, true); }
    }

    void Install()
    {
        constexpr auto kFeature = "Videos fill the screen";
        if (!VerifiedRuntime(kFeature))
            return;
        const auto scale = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Videos::CalculateScale }.address();
        const auto x = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Videos::CalculateXOffset }.address();
        const auto y = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Videos::CalculateYOffset }.address();
        if (!VerifySite(kFeature, scale, kScaleEntry) || !VerifySite(kFeature, x, kOffsetEntry) || !VerifySite(kFeature, y, kOffsetEntry))
            return;
        const fusionframework::hooks::Hook hooks[]{
            { scale, reinterpret_cast<void*>(&Scale), reinterpret_cast<void**>(&g_scale) },
            { x, reinterpret_cast<void*>(&XOffset), reinterpret_cast<void**>(&g_xOffset) },
            { y, reinterpret_cast<void*>(&YOffset), reinterpret_cast<void**>(&g_yOffset) },
        };
        if (fusionframework::hooks::Install(hooks, kFeature))
            spdlog::info("{}: installed", kFeature);
    }
}
