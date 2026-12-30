#pragma once
#include "core/Hud.h"

namespace fusionui::game::GameState {
    void RegisterMenu();          // once, at kGameDataReady
    void Enter(bool pauseGame, bool saving);
    void Leave();
    void Change(bool pausesGame, bool saving);
    bool Active();
    // nullptr when a modal may open.
    const char* ModalBlockedReason();
    const char* SettingsBlockedReason();
    // The title menu is open (kept by Host from menu open / close events; read on input threads).
    void SetAtTitle(bool open);
    bool AtTitle();
    // The pause menu is open (kept the same way): clients that do not opt in hide and give up input under it.
    void SetPauseMenu(bool open);
    bool PauseMenu();
    // The loaded mod that makes the game follow the device in use and picks its button prompts, or nullptr.
    const char* InputSwapper();
    // A game menu under FusionUI reads held input raw, so it must be stopped, not only disabled (core/InputHold.h).
    bool StopsHeldInput();
    // kPreLoadGame sets it, kPostLoadGame clears it (main thread); read from any thread.
    void SetSaveLoading(bool loading);
    // LoadingMenu, FaderMenu and a save load in progress; safe on the render thread.
    core::hud::LoadState Load();
    bool ConsoleOpen();
    // Around one frame's client draws (render thread): fo4::hud::Visible reads the menus once between them.
    void BeginDraw();
    void EndDraw();
}
