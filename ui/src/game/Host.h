#pragma once
#include "fusionui/Abi.h"
#include "core/Focus.h"
#include "core/InputTranslate.h"
#include "core/PointerClaim.h"
#include "core/SettingsRegistry.h"

#include <atomic>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::game {
    const FUSIONUI_HostApi* HostApiTable();
    // Runs once; `early` (the first main-menu frames) waits until the UI and renderer exist, else kGameDataReady starts it.
    void StartHost(bool early);
    void ArmEarlyStart();  // hooks MainMenu's advance to call StartHost(true)
    void OnF4SEMessage(const void* f4seMessage);

    class Host {
    public:
        Host();
        static Host& Get();

        void Start();
        FUSIONUI_ClientId RegisterClient(const FUSIONUI_ClientDesc& desc);
        // over: a modal opens above the focused one instead of being refused (FocusArbiter::OpenOver).
        bool Open(FUSIONUI_ClientId id, bool over = false);
        bool OpenSettings(FUSIONUI_ClientId id);
        std::uint32_t SettingsPanels(FUSIONUI_SettingsPanel* panels, std::uint32_t capacity);
        const char* SettingsCategory(FUSIONUI_ClientId id);
        std::filesystem::path SettingsSectionLogo(std::string_view category);
        void SetSettingsIndex(FUSIONUI_ClientId id, const FUSIONUI_SettingsEntry* entries, std::uint32_t count);
        std::uint32_t SearchSettings(const char* query, FUSIONUI_SettingsHit* out, std::uint32_t capacity);
        bool JumpToSetting(FUSIONUI_ClientId id, const char* page, const char* label);
        bool TakeSettingsJump(FUSIONUI_ClientId id, FUSIONUI_SettingsHit& out);
        void Close(FUSIONUI_ClientId id);
        void SetPausesGame(FUSIONUI_ClientId id, bool pausesGame);
        bool IsOpen(FUSIONUI_ClientId id);
        [[nodiscard]] bool Available() const { return available_; }
        [[nodiscard]] std::uint32_t ActiveDevice();
        void SetCursor(float x, float y);
        // Render thread.
        void ClaimPointer(FUSIONUI_ClientId id, float x0, float y0, float x1, float y1);
        // A left press with no modal up: true when an overlay claimed it, so the game must not see it.
        bool ClaimClick();
        void ReleaseClick();
        [[nodiscard]] bool WantsGameState();
        [[nodiscard]] bool FocusedCapturesCharacters();
        // Lock-free: Present skips all D3D and ImGui work while no client is open.
        [[nodiscard]] bool AnyOpen() const { return anyOpen_.load(std::memory_order_relaxed); }

        // events = false: no FusionUI modal holds input, so the event only moves the active device.
        void OnRawInput(const core::RawInput& input, bool events = true);
        void OnWindowFocus(bool focused);
        void CloseFocusedModal(const char* reason);
        // The pause menu opened or closed: a focused modal it hides gives up the game state, and takes it back after.
        void MenusChanged();
        void RenderClients(bool modalPass, ID3D11Device* device, ID3D11DeviceContext* context, float width, float height,
                           float deltaSeconds, std::uint32_t frameFlags);
        void DeviceLost();
        void SetRenderAvailable(bool available) { available_ = available; }
        // While set, the modals under the focused one are not drawn: the HUD element mover shows the game under it.
        void SetCoveredHidden(bool hidden) { coveredHidden_ = hidden; }

    private:
        struct Client {
            FUSIONUI_ClientDesc desc{};
            std::string name;
        };
        void ApplyGameState();
        // Under mutex_: a modal is focused and the pause / title menu does not hide it (core::hud::ShowsOverMenus).
        bool HoldsGameState();
        bool AllowsSaving();  // under mutex_
        Client* Find(FUSIONUI_ClientId id);

        std::mutex mutex_;
        core::FocusArbiter focus_;
        core::SettingsRegistry settings_;
        bool lastPanelLoaded_{};
        core::InputTranslator translator_;
        std::vector<FUSIONUI_Event> pending_;
        std::vector<core::PointerClaim> claims_;
        FUSIONUI_ClientId clickTarget_{};
        bool clickHeld_{};
        std::vector<FUSIONUI_Event> clickEvents_;
        // A deque: each client's desc.name points into its own entry, which registering another must not move.
        std::deque<Client> clients_;
        bool available_{};
        bool started_{};
        std::atomic<bool> wantsGameState_{};
        std::atomic<bool> anyOpen_{};
        std::atomic<bool> coveredHidden_{};
        float lastWidth_{};
        float lastHeight_{};
    };

    // Map game cursor units to render-target pixels and back.
    void CursorToPixels(float rawX, float rawY, float width, float height, float& x, float& y);
    void PixelsToCursor(float x, float y, float width, float height, float& rawX, float& rawY);
}
