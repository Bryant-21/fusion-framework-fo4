#include "fusionframework/Game.h"
#include "MenuWaitsForRenderer.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <atomic>

namespace fusionfixes::menuwaitsforrenderer
{
    namespace
    {
        constexpr std::string_view kFeature = "menu waits for renderer";
        std::array<std::uintptr_t, 1> g_original{};
        std::atomic_bool g_holding{ false };

        // The loading-screen thread opens queued menus before it first initialises the Scaleform renderer in the same
        // frame, and only that initialisation creates the image loader. With the intro skipped, MainMenu can already be
        // queued then, and its DLC banners hand their textures to a null loader (BSScaleformImageLoader::AddTexture).
        // Messages stay queued for the next call; the loader exists from the first frame on, so nothing changes later.
        void ProcessMessages(RE::UI* a_ui)
        {
            const auto* manager = RE::BSScaleformManager::GetSingleton();
            if (!manager || !manager->imageLoader) {
                if (!g_holding.exchange(true)) {
                    // Main::OnIdle updates the player and the calendar while no menu counts as open, and the calendar
                    // does not exist yet. The menus held back count as one until they are open.
                    ++a_ui->menuMode;
                    spdlog::info("{}: menus held until the UI image loader exists (the renderer is not initialised yet)", kFeature);
                }
                return;
            }
            reinterpret_cast<void (*)(RE::UI*)>(g_original[0])(a_ui);
            if (g_holding.exchange(false))
                --a_ui->menuMode;
        }
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature))
            return;
        const auto target = REL::Relocation<std::uintptr_t>{ fusionframework::ids::MenuWaitsForRenderer::ProcessMessages }.address();
        if (Detour(kFeature, std::array{ target }, std::array{ reinterpret_cast<std::uintptr_t>(&ProcessMessages) }, g_original))
            spdlog::info("{}: UI::ProcessMessages holds menus until the image loader exists", kFeature);
    }
}
