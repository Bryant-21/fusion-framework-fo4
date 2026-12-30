#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "fusionui/fo4/MenuRefs.h"

#include "core/InputHold.h"
#include "game/GameState.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <utility>

namespace fusionui::game::GameState {
    namespace {
        constexpr auto kMenuName = "FUSIONUI_CursorMenu";
        // Main::freezeTime alone does not stop the world in game; a kPausesGame menu is
        // the engine's own pause, the same one the Pip-Boy uses.
        constexpr auto kPauseMenuName = "FUSIONUI_PauseCursorMenu";
        RE::BSTSmartPointer<RE::BSInputEnableLayer> lock;
        std::atomic<bool> active{};
        const char* shownMenu{};
        std::atomic<bool> allowsSaving{};
        std::atomic<bool> atTitle{};
        std::atomic<bool> pauseMenu{};
        std::atomic<bool> saveLoading{};
        bool savedCursorOverride{};

        void SetGameCursorVisible(bool visible);

        template <bool Pauses>
        class StubMenu : public RE::IMenu {
        public:
            StubMenu() {
                menuFlags.set(RE::UI_MENU_FLAGS::kUsesCursor, RE::UI_MENU_FLAGS::kUpdateUsesCursor,
                              RE::UI_MENU_FLAGS::kCustomRendering);
                if constexpr (Pauses) menuFlags.set(RE::UI_MENU_FLAGS::kPausesGame);
                // The engine counts this flag as the menu opens and closes, so an open one never changes it.
                if (allowsSaving) menuFlags.set(RE::UI_MENU_FLAGS::kAllowSaving);
                menuName = Pauses ? kPauseMenuName : kMenuName;
                inputEventHandlingEnabled = false;
            }
            static RE::IMenu* Create(const RE::UIMessage&) { return new StubMenu(); }

            // The CursorMenu re-shows its arrow when menus open and refresh, so the hide is re-applied
            // every UI frame while FusionUI holds the game state.
            void AdvanceMovie(float a_timeDelta, std::uint64_t a_time) override {
                RE::IMenu::AdvanceMovie(a_timeDelta, a_time);
                if (active) SetGameCursorVisible(false);
            }
        };

        void Message(const char* menu, RE::UI_MESSAGE_TYPE type) {
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::BSFixedString(menu), type);
        }

        // FusionUI draws its own cursor, so the game's arrow is hidden while it is up. The CursorMenu
        // keeps running underneath, which keeps MenuCursor's position current.
        void SetGameCursorVisible(bool visible) {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) return;
            const auto menu = fusionui::fo4::menurefs::Get(RE::BSFixedString("CursorMenu"));
            if (!menu || !menu->uiMovie) return;
            // FO4's AS3 movies expose their root as root1; older ones as root.
            for (const auto* path : {"root1", "root"}) {
                Scaleform::GFx::Value root;
                if (menu->uiMovie->GetVariable(&root, path) && (root.IsDisplayObject() || root.IsObject())) {
                    root.SetMember("visible", Scaleform::GFx::Value(visible));
                    return;
                }
            }
        }
    }

    void RegisterMenu() {
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->RegisterMenu(kMenuName, StubMenu<false>::Create);
            ui->RegisterMenu(kPauseMenuName, StubMenu<true>::Create);
        }
    }

    void Enter(bool pauseGame, bool saving) {
        if (active) return;
        active = true;
        allowsSaving = saving;
        shownMenu = pauseGame ? kPauseMenuName : kMenuName;
        Message(shownMenu, RE::UI_MESSAGE_TYPE::kShow);
        if (auto* manager = RE::BSInputEnableManager::GetSingleton(); manager && !lock) {
            manager->AllocateNewLayer(lock, "FusionUI");
            if (lock)
                manager->EnableUserEvent(lock->layerID, RE::UserEvents::USER_EVENT_FLAG::kAll, false,
                                         RE::UserEvents::SENDER_ID::kMenu);
        }
        if (auto* controlMap = RE::ControlMap::GetSingleton()) controlMap->SetTextEntryMode(true);
        // MenuCursor drops mouse moves while a gamepad counts as active, and with a device switcher (Addictol) that is
        // the last device of the frame, so stick noise after a mouse move freezes the pointer. The console sets the
        // same override.
        if (auto* cursor = RE::MenuCursor::GetSingleton())
            savedCursorOverride = std::exchange(cursor->allowGamepadCursorOverride, true);
        if (auto* ui = RE::UI::GetSingleton()) ui->RefreshCursor();
        SetGameCursorVisible(false);
    }

    void Leave() {
        if (!active) return;
        active = false;
        Message(shownMenu, RE::UI_MESSAGE_TYPE::kHide);
        shownMenu = nullptr;
        lock.reset();
        if (auto* controlMap = RE::ControlMap::GetSingleton()) controlMap->SetTextEntryMode(false);
        if (auto* cursor = RE::MenuCursor::GetSingleton()) cursor->allowGamepadCursorOverride = savedCursorOverride;
        SetGameCursorVisible(true);
    }

    void Change(bool pausesGame, bool saving) {
        if (!active) return;
        if (saving != allowsSaving) {
            Leave();
            Enter(pausesGame, saving);
            return;
        }
        const auto* nextMenu = pausesGame ? kPauseMenuName : kMenuName;
        if (shownMenu == nextMenu) return;
        Message(nextMenu, RE::UI_MESSAGE_TYPE::kShow);
        Message(shownMenu, RE::UI_MESSAGE_TYPE::kHide);
        shownMenu = nextMenu;
    }

    bool Active() { return active; }
    void SetAtTitle(bool open) { atTitle = open; }
    bool AtTitle() { return atTitle; }
    void SetPauseMenu(bool open) { pauseMenu = open; }
    bool PauseMenu() { return pauseMenu; }
    const char* InputSwapper() {
        static const char* const name = [] -> const char* {
            for (const char* dll : {"Addictol.dll", "WIO-InputSwapper.dll"})
                if (REX::W32::GetModuleHandleA(dll)) return dll;
            return nullptr;
        }();
        return name;
    }

    bool StopsHeldInput() {
        const auto* ui = RE::UI::GetSingleton();
        static const RE::BSFixedString pauseCursorMenu(kPauseMenuName);
        // CommonLib has no class for the robot and recipe benches.
        static const std::array workbenches{RE::BSFixedString(RE::ExamineMenu::MENU_NAME), RE::BSFixedString(RE::PowerArmorModMenu::MENU_NAME),
                                            RE::BSFixedString("RobotModMenu"), RE::BSFixedString("CookingMenu")};
        return core::StopsHeldInput(atTitle, ui ? ui->menuMode : 0u, fusionui::fo4::menurefs::IsOpen(pauseCursorMenu),
                                    std::ranges::any_of(workbenches, [](const auto& name) { return fusionui::fo4::menurefs::IsOpen(name); }));
    }
    void SetSaveLoading(bool loading) { saveLoading = loading; }

    core::hud::LoadState Load() {
        static const RE::BSFixedString loadingMenu(RE::LoadingMenu::MENU_NAME), faderMenu("FaderMenu");
        return {.loadingMenu = fusionui::fo4::menurefs::IsOpen(loadingMenu),
                .faderMenu = fusionui::fo4::menurefs::IsOpen(faderMenu),
                .saveLoading = saveLoading,
                .mainMenu = atTitle};
    }

    bool ConsoleOpen() { return fusionui::fo4::menurefs::IsOpen(RE::Console::MENU_NAME); }

    // Modals read and drive the loaded game: at the main menu the player exists but is not set up,
    // so reading its actor values crashes.
    const char* ModalBlockedReason() {
        auto* ui = RE::UI::GetSingleton();
        if (!ui) return "the UI is not ready";
        if (saveLoading || fusionui::fo4::menurefs::IsOpen(RE::LoadingMenu::MENU_NAME)) return "a loading screen";
        if (fusionui::fo4::menurefs::IsOpen(RE::MainMenu::MENU_NAME)) return "the main menu";
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->parentCell) return "no game is loaded";
        return nullptr;
    }

    // MOD SETTINGS also opens from the title menu, so players can configure mods before loading a save; panels that
    // need a loaded game check GameLoaded() themselves.
    const char* SettingsBlockedReason() {
        if (!RE::UI::GetSingleton()) return "the UI is not ready";
        if (saveLoading || fusionui::fo4::menurefs::IsOpen(RE::LoadingMenu::MENU_NAME)) return "a loading screen";
        if (fusionui::fo4::menurefs::IsOpen<RE::MainMenu>()) return nullptr;
        return ModalBlockedReason();
    }
}
