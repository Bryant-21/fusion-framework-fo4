#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "fusionui/fo4/MenuRefs.h"

#include "fusionui/fo4/HudGame.h"
#include "core/Hud.h"

namespace fusionui::fo4::hud {
    namespace {
        bool Open(const RE::UI& ui, std::string_view name) { return fusionui::fo4::menurefs::IsOpen(RE::BSFixedString(name)); }
    }

    bool Visible(std::span<const std::string_view> alsoHiddenBy) {
        core::hud::MenuState state;
        auto* ui = RE::UI::GetSingleton();
        state.uiReady = ui != nullptr;
        if (ui) {
            state.hudMenuOpen = Open(*ui, "HUDMenu");
            state.menusHidden = !ui->GetRuntimeData().menuSystemVisible;
            state.loading = Open(*ui, "LoadingMenu");
            state.mainMenu = Open(*ui, "MainMenu");
            state.blockingMenus = core::hud::BlockingMenus([&](std::string_view name) { return Open(*ui, name); });
            for (const auto name : alsoHiddenBy) state.blockingMenus += Open(*ui, name) ? 1 : 0;
        }
        const auto* player = RE::PlayerCharacter::GetSingleton();
        state.gameLoaded = player && player->parentCell;
        return core::hud::ShouldDraw(state);
    }

    std::optional<ImVec2> Project(float x, float y, float z, ImVec2 viewport, float margin) {
        // FO4's own HUD markers project through the copy of the world camera HUDMenuUtils takes, under its lock, before
        // each frame's world is drawn. The live camera read here, unlocked and at Present, is not guaranteed to be the
        // camera that frame was drawn with, and markers drawn from it shook against the world.
        RE::NiPoint3 screen{0, 0, -1};  // left untouched (behind the camera) when there is no copy yet or no projection
        RE::HUDMenuUtils::WorldPtToScreenPt3(RE::NiPoint3{x, y, z}, screen);
        const auto pixel = core::hud::NormalizedToScreen(screen.x, screen.y, screen.z, viewport.x, viewport.y, margin);
        if (!pixel) return std::nullopt;
        return ImVec2{(*pixel)[0], (*pixel)[1]};
    }

    std::optional<ImVec2> Project(float x, float y, float z, float margin) {
        return Project(x, y, z, ImGui::GetIO().DisplaySize, margin);
    }
}
