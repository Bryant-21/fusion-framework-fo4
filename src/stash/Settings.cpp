#include "fusionframework/Game.h"
#include "Settings.h"
#include "CatalogRules.h"
#include "Stash.h"
#include "Text.h"
#include "../FrameworkToml.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>
#include <array>
#include <string>

namespace fusionframework::stash::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionframework::config::Document;

constexpr const char* kTable{ "Stash" };
bool pluginGone{};

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("stashSettings", { -theme::Px(24), -theme::Px(16) });
        w::Title(i18n::Text("Stash"));
        const auto values = Load();
        w::BeginRow(i18n::Text("Shared stash"), values.enabled != StorageRequested());
        if (w::Switch("##shared", values.enabled))
            FrameworkToml().Update([&](Document& d) { d.Set(kTable, "sSharedStash", values.enabled ? "off" : "on"); });
        w::EndRow(i18n::Text("Stash boxes share one inventory, and every crafting bench uses it. Requires restart."));
        if (pluginGone) w::Muted(i18n::Text("Needs FusionFramework.esl in your load order."));
        w::Heading(i18n::Text("Weight limit"));
        w::BeginRow(i18n::Text("Cap the stash's weight"), values.weightLimit != Values{}.weightLimit);
        if (w::Switch("##on", values.weightLimit))
            FrameworkToml().Update([&](Document& d) { d.Set(kTable, "bStashWeightLimit", !values.weightLimit); });
        w::EndRow(i18n::Text("Deposits over the cap come back to you. Scrapbox and ammo box contents don't count."));
        const std::array<std::string, kLimits.size()> texts{ i18n::Text("100 lb"), i18n::Text("400 lb"), i18n::Text("800 lb"), i18n::Text("1200 lb") };
        const std::array<const char*, kLimits.size()> labels{ texts[0].c_str(), texts[1].c_str(), texts[2].c_str(), texts[3].c_str() };
        const auto current = static_cast<int>(std::ranges::find(kLimits, values.limitPounds) - kLimits.begin());
        w::BeginRow(i18n::Text("Weight cap"), values.limitPounds != Values{}.limitPounds);
        if (const int picked = w::Segmented("##stashLimit", labels, current); picked >= 0 && picked != current)
            FrameworkToml().Update([&](Document& d) { d.Set(kTable, "iStashWeightLimit", kLimits[picked]); });
        w::EndRow(i18n::Text("The most the stash can hold, in pounds: 100, 400, 800 or 1200."));
        ImGui::EndChild();
    }
};
Page page;
} // namespace

Values Load()
{
    const auto document = FrameworkToml().Load();
    Values values;
    values.enabled = catalog::StorageOn(document.GetString(kTable, "sSharedStash", "auto"), document.GetBool(kTable, "bSharedStash", false), StorageRequested());
    values.weightLimit = document.GetBool(kTable, "bStashWeightLimit", values.weightLimit);
    const auto pounds = document.GetInt(kTable, "iStashWeightLimit", values.limitPounds);
    // Only the listed caps are offered; anything else reads as the default.
    if (std::ranges::find(kLimits, pounds) != kLimits.end()) values.limitPounds = static_cast<int>(pounds);
    return values;
}

void RegisterPage(bool pluginMissing)
{
    pluginGone = pluginMissing;
    fusionui::Register(page, { .name = "FusionFrameworkStash", .settings = true, .settingsLabel = "Stash",
                               .settingsIcon = fusionui::modern::icon::Spawn, .settingsCategory = "Fusion Setup",
                               .settingsReset = [] {
                                   const Values defaults;
                                   FrameworkToml().Update([&](Document& d) {
                                       d.Remove(kTable, "bSharedStash");
                                       d.Set(kTable, "sSharedStash", "auto");
                                       d.Set(kTable, "bStashWeightLimit", defaults.weightLimit);
                                       d.Set(kTable, "iStashWeightLimit", defaults.limitPounds);
                                   });
                               } });
}

} // namespace fusionframework::stash::settings
