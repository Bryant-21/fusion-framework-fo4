// The ways into Fusion UI in one small plugin: a window of its own (docs/authors/ui.md), settings pages under its own heading
// (settings.md), a HUD element the player can move (hud-elements.md) and a button on the Pip-Boy (hint-bars.md).
#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>

#include "fusionframework/PluginToml.h"
#include "fusionframework/Require.h"
#include "fusionframework/Translations.h"
#include "fusionhud/Provider.h"
#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/HudElements.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/Support.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <atomic>
#include <format>
#include <string>

namespace {
namespace config = fusionframework::config;
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionframework::translations::Text;

// The heading in Fusion Settings; Sections/ExampleMods.toml has the same key and gives it a logo.
constexpr auto kSection = "$ExtensionSample_Section";

// Built at its first use and never as a global: its constructor is in FusionFramework.dll, which may be missing.
config::Store& Config()
{
    static config::Store store{config::PluginTomlPath("ExtensionSample"), "[Clock]\nb24Hour = true\n"};
    return store;
}

std::atomic<FUSIONUI_HudElementId> clockElement{};

std::string ClockText(float gameHour)
{
    const auto minutes = static_cast<int>(gameHour * 60) % (24 * 60);
    if (Config().LoadShared()->GetBool("Clock", "b24Hour", true)) return std::format("{:02}:{:02}", minutes / 60, minutes % 60);
    return std::format("{}:{:02} {}", (minutes / 60 + 11) % 12 + 1, minutes % 60, minutes < 12 * 60 ? "AM" : "PM");
}

void DrawClock(FUSIONUI_HudElementId id, float gameHour)
{
    const auto text = ClockText(gameHour);
    // Measured in stage units; place() answers in pixels, with the player's own scale in at.scale.
    constexpr float kSize = 40;
    auto* font = ImGui::GetFont();
    const float width = font->CalcTextSizeA(kSize, FLT_MAX, 0, text.c_str()).x;
    FUSIONUI_HudPlacement at{.size = sizeof(at)};
    if (!FUSIONUI_HudElements()->place(id, width, kSize, &at)) return;
    ImGui::GetBackgroundDrawList()->AddText(font, kSize * at.scale, {at.x, at.y}, at.color, text.c_str());
}

void AddClock()
{
    const FUSIONUI_HudElementDesc clock{
        .size = sizeof(clock),
        .id = "ExtensionSample.clock",
        .label = "$ExtensionSample_Clock",
        .box = {.anchor = FUSIONUI_HUD_ANCHOR_TOP, .x = 0, .y = 60, .width = 90, .height = 40},
        .preview = [](void*, FUSIONUI_HudElementId id) { DrawClock(id, 13.5F); },
    };
    clockElement = FUSIONUI_HudElements()->add(&clock);
}

class Hud final : public fusionui::Client {
    void Draw(const fusionui::FrameContext&) override
    {
        const auto* calendar = RE::Calendar::GetSingleton();
        if (calendar && calendar->gameHour) DrawClock(clockElement, calendar->gameHour->value);
    }
};

class ClockWindow final : public fusionui::Client {
    void OnContextCreated(const fusionui::FrameContext&) override { theme::LoadFonts(fusionui::AssetDir() / "fonts"); }

    void Draw(const fusionui::FrameContext&) override
    {
        theme::Apply(fusionui::common::UiScale());
        bool open = !ImGui::IsKeyPressed(ImGuiKey_Escape) && !ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight);
        ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, {0.5F, 0.5F});
        ImGui::Begin(Text("$ExtensionSample_Clock", "Clock").c_str(), &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
        if (const auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour) {
            ImGui::PushFont(nullptr, theme::Px(64));
            ImGui::TextUnformatted(ClockText(calendar->gameHour->value).c_str());
            ImGui::PopFont();
        }
        ImGui::End();
        if (!open) fusionui::Close(*this);
    }
};

// A settings client gets the bare page: keep off its edges and let it scroll.
void BeginPage()
{
    ImGui::SetCursorPos({theme::Px(24), theme::Px(20)});
    ImGui::BeginChild("page", {-theme::Px(24), -theme::Px(16)});
}

class SettingsPage final : public fusionui::Client {
    void Draw(const fusionui::FrameContext&) override
    {
        BeginPage();
        w::Title(Text("$ExtensionSample_Title", "Extension Sample"));
        const bool full = Config().LoadShared()->GetBool("Clock", "b24Hour", true);
        w::BeginRow(Text("$ExtensionSample_24Hour", "24-hour clock"), !full);
        if (w::Switch("##24hour", full)) Config().Update([&](config::Document& document) { document.Set("Clock", "b24Hour", !full); });
        w::EndRow(Text("$ExtensionSample_24HourHelp", "Off shows AM and PM."));
        ImGui::EndChild();
    }
};

class SupportPage final : public fusionui::Client {
    void Draw(const fusionui::FrameContext&) override
    {
        static constexpr fusionui::modern::SupportLink kLinks[]{
            {fusionui::modern::icon::Star, "$ExtensionSample_OtherMods", "https://www.nexusmods.com/fallout4", IM_COL32(0xF2, 0x8C, 0x28, 0xFF)},
        };
        BeginPage();
        fusionui::modern::SupportPage(kLinks);
        ImGui::EndChild();
    }
};

Hud hud;
ClockWindow clockWindow;
SettingsPage settingsPage;
SupportPage supportPage;

// The Pip-Boy's hint bar is Fusion HUD's: without it there is no button, and everything else here works.
void AddPipboyButton()
{
    const auto* fusionHud = fusionhud::FindHost();
    if (!fusionHud) return;
    FUSIONHUD_Provider provider{.size = sizeof(provider), .name = "ExtensionSample"};
    provider.pipboyHotkeys = [](void*, FUSIONHUD_PipboyHotkeySink* sink) {
        const auto label = Text("$ExtensionSample_OpenClock", "Open Clock");
        const FUSIONHUD_PipboyHotkey button{
            .size = sizeof(button),
            .id = "openClock",
            .key = "O",
            .label = label.c_str(),
            .enabled = 1,
            .flags = FUSIONHUD_HOTKEY_KEYBOARD | FUSIONHUD_HOTKEY_PAD | FUSIONHUD_HOTKEY_AFTER_CLOSE,
            .keyboard = 'O',
        };
        sink->add(sink->host, &button);
    };
    provider.pipboyHotkey = [](void*, const char*) { fusionui::Open(clockWindow); };
    fusionHud->registerProvider(&provider);
}

void OnMessage(F4SE::MessagingInterface::Message* message)
{
    if (message->type != F4SE::MessagingInterface::kGameDataReady) return;
    fusionframework::translations::Load("ExtensionSample");
    fusionui::Open(hud);
    AddPipboyButton();
}
}

// F4SE for 1.10.163 asks this; later ones read F4SEPlugin_Version.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface*, F4SE::PluginInfo* info)
{
    info->infoVersion = F4SE::PluginInfo::kVersion;
    info->name = "ExtensionSample";
    info->version = 1;
    return true;
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* f4se)
{
    F4SE::Init(f4se);
    // First of all: without FusionFramework.dll, or with an older one, every other call here would crash. The player is told.
    if (!fusionframework::require::Check("Extension Sample", {fusionframework::require::kFramework}).empty()) return true;
    if (!fusionui::ImGuiMatches()) {
        spdlog::error("built with other ImGui headers than FusionFramework.dll: nothing is drawn");
        return true;
    }
    AddClock();
    fusionui::Register(hud, {.name = "ExtensionSampleHud", .modal = false});
    fusionui::Register(clockWindow, {.name = "ExtensionSampleClock"});
    fusionui::Register(settingsPage, {.name = "ExtensionSample", .settings = true, .settingsLabel = "$ExtensionSample_Title", .settingsCategory = kSection, .settingsVersion = "1.0.0"});
    fusionui::Register(supportPage, {.name = "ExtensionSampleSupport", .settings = true, .settingsLabel = "$ExtensionSample_Support", .settingsCategory = kSection});
    F4SE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
