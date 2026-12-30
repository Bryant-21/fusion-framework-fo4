#include "fusionframework/Game.h"

#include "PluginLimit.h"
#include "PluginLimitRules.h"

#include "kit/Localization.h"

#include <atomic>
#include <string>

namespace fusionfixes::pluginlimit {
    namespace {
        std::string g_notice;

        class Dismiss final : public RE::IMessageBoxCallback {
        public:
            void operator()(std::uint8_t) override {}
        };

        void ShowOnce()
        {
            static std::atomic_bool shown;
            if (shown.exchange(true))
                return;
            F4SE::GetTaskInterface()->AddUITask([] {
                if (auto* manager = RE::MessageMenuManager::GetSingleton())
                    manager->Create("", g_notice.c_str(), new Dismiss, RE::WARNING_TYPES::kDefault, "OK");
            });
        }

        class MainMenuWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event.opening && a_event.menuName == RE::MainMenu::MENU_NAME)
                    ShowOnce();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MainMenuWatch g_watch;
    }

    void Install()
    {
        const auto* data = RE::TESDataHandler::GetSingleton();
        auto* ui = RE::UI::GetSingleton();
        if (!data || !ui || !g_notice.empty())
            return;
        // The list keeps every active plugin, also those whose number did not fit.
        const auto& full = data->compiledFileCollection.files;
        const std::size_t active = full.size();
        if (!Surplus(active)) {
            spdlog::info("plugin limit: {} of {} full plugins", active, kMaxFull);
            return;
        }
        const auto names = SurplusNames(active, [&](std::size_t i) { return full[static_cast<std::uint32_t>(i)]->GetFilename(); });
        spdlog::error("plugin limit: {} full plugins are active, the game has room for {}. Past the limit:\n{}", active, kMaxFull, names);
        using fusionui::localization::Format;
        g_notice = Format("{} full plugins (.esm and .esp) are active, but Fallout 4 only has room for {}. Saves can lose data and crash when you load them.",
                       active, kMaxFull) +
                   "\n\n" + Format("Turn off at least {} before you play. These are past the limit:", Surplus(active)) + "\n" + names;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_watch);
        if (ui->GetMenuOpen(RE::MainMenu::MENU_NAME))
            ShowOnce();
    }
}
