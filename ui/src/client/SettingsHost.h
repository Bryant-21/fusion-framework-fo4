#pragma once
#include "fusionui/FusionUI.h"
#include "fusionui/modern/Widgets.h"

#include <map>
#include <optional>
#include <string>

namespace fusionui::client {
    class SettingsHost {
    public:
        static std::string Title(const char* label, const char* version);
        explicit SettingsHost(std::string title = {}, std::string label = {}, void (*reset)() = nullptr)
            : title_(std::move(title)), label_(std::move(label)), reset_(reset) {}
        void Draw(Client& client, const FrameContext& frame, bool familyControlled = false);
        // The category logos every host shares; reloaded on the next draw.
        static void ReleaseDeviceObjects();
        void Reset() { closeArmed_ = false; popupWasOpen_ = false; activeWasSet_ = false; navigationRestored_ = false; modPages_.reset(); }

    private:
        void DrawResetAll();
        void DrawPages(Client& client, const FrameContext& frame, float indent);
        // Whether this mod, not the open one, shows its page links in the sidebar now, or could.
        bool OtherHasPages(FUSIONUI_ClientId id, const FrameContext& frame);
        void DrawOtherPages(FUSIONUI_ClientId id, const FrameContext& frame, float indent);

        std::string title_;
        std::string label_;
        void (*reset_)() = nullptr;
        bool closeArmed_{};
        bool popupWasOpen_{};
        bool activeWasSet_{};
        bool fullscreen_{};
        bool autoExpand_{};
        bool navigationExpanded_{};
        std::optional<bool> modPages_;  // unset until the mod has drawn its page links once
        bool navigationRestored_{};
        bool panelFilters_{};  // the panel read SettingsSearch() last time it drew, so it filters its own rows
        bool panelProbed_{};
        bool helpStrip_{};  // the panel has drawn a setting with a description
        std::map<std::string, bool> favorites_;
        std::map<std::string, bool> collapsed_;
        modern::w::QuickSettingsState appearance_;
    };
}
