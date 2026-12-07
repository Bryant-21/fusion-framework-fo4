#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "fusionui/fo4/MenuRefs.h"

#include "fusionui/fo4/HudGame.h"
#include "core/FrameValue.h"
#include "core/Hud.h"
#include "game/GameState.h"

#include <map>
#include <mutex>
#include <string>

namespace fusionui::fo4::hud {
    namespace {
        // Interning a name takes the engine's string pool lock, so each name is interned once.
        bool Open(std::string_view name) {
            static std::mutex mutex;
            static std::map<std::string, RE::BSFixedString, std::less<>> names;
            const RE::BSFixedString* interned{};
            {
                const std::lock_guard lock(mutex);
                auto found = names.find(name);
                if (found == names.end()) found = names.emplace(std::string(name), RE::BSFixedString(name)).first;
                interned = &found->second;
            }
            return fusionui::fo4::menurefs::IsOpen(*interned);
        }

        // Per thread: only the render thread draws, and callers on other threads read live.
        thread_local core::FrameValue<core::hud::MenuState> frameMenus;

        core::hud::MenuState ReadMenus() {
            core::hud::MenuState state;
            auto* ui = RE::UI::GetSingleton();
            state.uiReady = ui != nullptr;
            if (ui) {
                state.hudMenuOpen = Open("HUDMenu");
                state.menusHidden = !ui->GetRuntimeData().menuSystemVisible;
                state.loading = Open("LoadingMenu");
                state.mainMenu = Open("MainMenu");
                state.blockingMenus = core::hud::BlockingMenus(Open);
            }
            const auto* player = RE::PlayerCharacter::GetSingleton();
            state.gameLoaded = player && player->parentCell;
            return state;
        }
    }

    bool Visible(std::span<const std::string_view> alsoHiddenBy) {
        auto state = frameMenus.Get(ReadMenus);
        for (const auto name : alsoHiddenBy) state.blockingMenus += Open(name) ? 1 : 0;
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

namespace fusionui::game::GameState {
    void BeginDraw() { fusionui::fo4::hud::frameMenus.Begin(); }
    void EndDraw() { fusionui::fo4::hud::frameMenus.End(); }
}
