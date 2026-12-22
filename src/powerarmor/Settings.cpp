#include "fusionframework/Game.h"
#include "Settings.h"
#include "Text.h"
#include "../FrameworkToml.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>
#include <string>

namespace fusionframework::powerarmor::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionframework::config::Document;

constexpr const char* kTable{ "PowerArmor" };
bool pluginGone{};

void Toggle(const char* key, bool on, bool fallback, const std::string& label, const std::string& help)
{
    ImGui::PushID(key);
    w::BeginRow(label, on != fallback);
    if (w::Switch("##on", on)) FrameworkToml().Update([&](Document& d) { d.Set(kTable, key, !on); });
    w::EndRow(help);
    ImGui::PopID();
}

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("powerArmorSettings", { -theme::Px(24), -theme::Px(16) });
        w::Title(i18n::Text("Power Armor"));
        const auto values = Load();
        Toggle("bChassisStorage", values.enabled, Values{}.enabled, i18n::Text("Collect frames"),
               i18n::Text("Adds COLLECT to power armor frames you have used, turning the frame into a chassis in your inventory. Off keeps placing stored chassis and recovering lost ones, so nothing stored is ever stranded."));
        if (pluginGone) w::Muted(i18n::Text("Needs FusionFramework.esl in your load order."));

        w::Heading(i18n::Text("Returning frames"));
        Toggle("bRecallFrames", values.recall, Values{}.recall, i18n::Text("Frames return by themselves"),
               i18n::Text("A frame you leave or place returns to your inventory as a chassis after 60 seconds, unless it stands at a power armor station. Turning it off stops a countdown that is running."));
        ImGui::BeginDisabled(!values.recall);
        int tracked = values.maxTracked;
        w::BeginRow(i18n::Text("Most recently used frames that return by themselves"), tracked != Values{}.maxTracked);
        if (w::SliderInt("##trackedFrames", tracked, kMinTracked, kMaxTracked) && tracked != values.maxTracked)
            FrameworkToml().Update([&](Document& d) { d.Set(kTable, "iTrackedFrames", tracked); });
        w::EndRow(i18n::Text("How many of your most recently used frames return by themselves, 1 to 20."));
        ImGui::EndDisabled();
        w::Muted(i18n::Text("Changes apply when the pause menu closes."));
        ImGui::EndChild();
    }
};
Page page;
} // namespace

Values Load()
{
    const auto document = FrameworkToml().Load();
    Values values;
    values.enabled = document.GetBool(kTable, "bChassisStorage", values.enabled);
    values.recall = document.GetBool(kTable, "bRecallFrames", values.recall);
    values.maxTracked = static_cast<int>(std::clamp<std::int64_t>(
        document.GetInt(kTable, "iTrackedFrames", values.maxTracked), kMinTracked, kMaxTracked));
    return values;
}

void RegisterPage(bool pluginMissing)
{
    pluginGone = pluginMissing;
    fusionui::Register(page, { .name = "FusionFrameworkPowerArmor", .settings = true, .settingsLabel = "Power Armor",
                               .settingsIcon = fusionui::modern::icon::Armor, .settingsCategory = "Fusion Setup",
                               .settingsReset = [] {
                                   const Values defaults;
                                   FrameworkToml().Update([&](Document& d) {
                                       d.Set(kTable, "bChassisStorage", defaults.enabled);
                                       d.Set(kTable, "bRecallFrames", defaults.recall);
                                       d.Set(kTable, "iTrackedFrames", defaults.maxTracked);
                                   });
                               } });
}

} // namespace fusionframework::powerarmor::settings
