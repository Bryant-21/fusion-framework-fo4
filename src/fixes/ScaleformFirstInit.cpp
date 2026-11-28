#include "fusionframework/Game.h"
#include "ScaleformFirstInit.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

namespace fusionfixes::scaleforminit
{
    namespace
    {
        using Initialize = void (*)(void*);
        Initialize g_initialize = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_ScaleformFirstInit" };

        // Main::StartUp leaves the device context cleared (Renderer::Begin calls ClearState) and counts on the
        // loading-screen thread to initialise Scaleform, which binds the frame buffer first (LoadingMenu::Render).
        // When that thread starts after StartUp has already hidden the loading menu, the first Main::Swap
        // initialises Scaleform instead, binds nothing, and the HAL dereferences a null render target view.
        void InitializeWithFrameBuffer(void* a_renderer)
        {
            const auto* renderer = RE::BSGraphics::GetRendererData();
            auto* context = renderer ? renderer->context : nullptr;
            auto* frameBuffer = renderer ? renderer->renderTargets[0].rtView : nullptr;
            REX::W32::ID3D11RenderTargetView* bound = nullptr;
            if (context)
                context->OMGetRenderTargets(1, &bound, nullptr);
            if (bound)
                bound->Release();
            const bool bind = context && frameBuffer && !bound;
            if (bind) {
                context->OMSetRenderTargets(1, &frameBuffer, nullptr);
                spdlog::info("Scaleform first init: frame buffer bound for Main::Swap (the loading thread had not initialised it)");
            }
            g_initialize(a_renderer);
            if (bind)
                context->OMSetRenderTargets(0, nullptr, nullptr);
        }
    }

    void Install()
    {
        if (!VerifiedRuntime("Scaleform first init"))
            return;
        using namespace fusionframework::ids::ScaleformFirstInit;
        const auto site = REL::Relocation<std::uintptr_t>{ RE::ID::Main::Swap }.address() + kInitializeCallOffset;
        const auto target = REL::Relocation<std::uintptr_t>{ RE::ID::BSScaleformRenderer::Initialize }.address();
        if (!CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
            spdlog::warn("Scaleform first init unchanged: Main::Swap+0x{:X} does not call BSScaleformRenderer::Initialize; jump owner={}",
                kInitializeCallOffset, JumpOwner(site));
            return;
        }
        g_trampoline.create(16);
        g_initialize = reinterpret_cast<Initialize>(g_trampoline.write_call<5>(site, &InitializeWithFrameBuffer));
        spdlog::info("Scaleform first init: Main::Swap binds the frame buffer when nothing is bound");
    }
}
