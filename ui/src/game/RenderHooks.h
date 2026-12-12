#pragma once
#include <Windows.h>

namespace fusionui::game::RenderHooks {
    void Install();
    // Main thread, from the title menu: warns once and marks FusionUI unavailable if no frame came through the hook.
    void CheckPresenting();
    bool RendererReady();
    HWND Window();
}
