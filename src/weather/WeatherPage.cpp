#include "Weather.h"
#include "../FrameworkToml.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <array>
#include <cmath>
#include <string>

namespace fusionframework::weather {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionui::localization::Text;

template <class T>
void Save(const char* key, T value)
{
    FrameworkToml().Update([&](config::Document& d) { d.Set("Weather", key, value); });
}

class Page final : public fusionui::Client {
public:
    void Draw(const fusionui::FrameContext&) override
    {
        const auto now = ReadSettings();
        ImGui::SetCursorPos({theme::Px(24), theme::Px(20)});
        ImGui::BeginChild("fusionWeather", {-theme::Px(24), -theme::Px(16)});
        w::Title(Text("Weather"));
        w::Muted(Text("Snow, dust, ash and radiation storms, for mods that bring them."));
        if (w::Switch(Text("Weather effects").c_str(), now.enabled)) Save("bEnabled", !now.enabled);
        w::Tooltip(Text("Draws the snow, dust and ash other mods ask for. The game's own rain is not touched.").c_str());
        if (now.enabled) {
            w::Heading(Text("Density"));
            if (!editing_) percent_ = now.density * 100;
            ImGui::SetNextItemWidth(-1);
            w::SliderFloat("##weatherDensity", percent_, kLeastDensity * 100, kMostDensity * 100, "%.0f%%");
            editing_ = ImGui::IsItemActive();
            if (ImGui::IsItemDeactivatedAfterEdit()) Save("fDensity", std::round(percent_) / 100);
            w::Tooltip(Text("How thick the snow, dust and ash are. Less is faster.").c_str());

            w::Heading(Text("Haze and distant storms"));
            const std::array names{Text("Off"), Text("Low"), Text("Medium"), Text("High")};
            const std::array labels{names[0].c_str(), names[1].c_str(), names[2].c_str(), names[3].c_str()};
            if (const int picked = w::Segmented("##weatherVolumetrics", labels, now.volumetrics); picked >= 0 && picked != now.volumetrics)
                Save("iVolumetrics", static_cast<std::int64_t>(picked));
            w::Tooltip(Text("The blowing haze around you and the storms you see from far away. Lower is faster.").c_str());
        }
        ImGui::EndChild();
    }

private:
    float percent_ = 100;
    bool editing_ = false;
};
Page page;
}

void RegisterPage()
{
    fusionui::Register(page, {.name = "FusionFrameworkWeather", .settings = true, .settingsLabel = "Weather",
                              .settingsIcon = fusionui::modern::icon::Cloud, .settingsCategory = "Fusion Setup"});
}
}
