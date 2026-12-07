#pragma once
#include "fusionui/FusionUI.h"
#include "client/InputMap.h"
#include "client/PadPointer.h"
#include "client/SettingsHost.h"
#include "core/PadKeyboard.h"

#include <atomic>
#include <string>
#include <vector>

struct ImGuiContext;

namespace fusionui::client {
    class ClientRuntime {
    public:
        ClientRuntime(Client& client, std::string name, bool padPointer = true, bool scaleWithResolution = true,
                      bool settings = false, std::string settingsTitle = {}, std::string settingsLabel = {},
                      void (*settingsReset)() = nullptr);
        ~ClientRuntime();
        ClientRuntime(const ClientRuntime&) = delete;
        ClientRuntime& operator=(const ClientRuntime&) = delete;

        void Render(const FUSIONUI_Frame& frame);
        void DeviceLost();
        void FocusChanged(bool focused);
        [[nodiscard]] const std::string& Name() const { return name_; }
        [[nodiscard]] ImGuiContext* Context() const { return context_; }
        // The clickable under the cursor in the last frame drawn (common::ClaimPointer), for the host.
        [[nodiscard]] const std::optional<std::pair<ImVec2, ImVec2>>& PointerClaim() const { return claim_; }

    private:
        FrameContext Context(const FUSIONUI_Frame& frame) const;

        Client& client_;
        std::string name_;
        bool scaleWithResolution_{true};
        bool settings_{};
        SettingsHost settingsHost_;
        ImGuiContext* context_{};
        ID3D11Device* device_{};
        bool backend_{};
        bool created_{};
        StickState sticks_{};
        std::atomic<bool> resetInput_{};
        PadPointer pointer_;
        core::PadKeyboard keyboard_;
        bool backCancels_{};
        std::vector<FUSIONUI_Event> keyboardEvents_;
        std::vector<FUSIONUI_Event> events_;
        std::optional<std::pair<ImVec2, ImVec2>> claim_;
    };
}
