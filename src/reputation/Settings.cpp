#include "fusionframework/Game.h"
#include "../FrameworkToml.h"
#include "Registry.h"
#include "Settings.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <algorithm>
#include <mutex>
#include <utility>

namespace fusionframework::reputation::settings {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionframework::config::Document;
using fusionui::localization::Text;

constexpr const char* kTable{ "Reputation" };

std::mutex cacheLock;
Values cache;
bool cached{};

Values Read()
{
    const auto document = FrameworkToml().Load();
    Values values;
    values.karma = document.GetBool(kTable, "bKarma", values.karma);
    values.reputation = document.GetBool(kTable, "bReputation", values.reputation);
    values.hostility = document.GetBool(kTable, "bHostility", values.hostility);
    values.scale = std::clamp(static_cast<float>(document.GetFloat(kTable, "fScale", values.scale)), 0.1F, 5.0F);
    return values;
}

void Reload()
{
    const auto values = Read();
    const std::scoped_lock guard(cacheLock);
    cache = values;
    cached = true;
}

// Hostility only follows standing changes; a switch flipped from the page must reconcile the factions now.
void ApplyChange()
{
    Reload();
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([] { registry::ReconcileHostility(); });
}

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkReputation", { -theme::Px(24), -theme::Px(16) });
        w::Title(Text("Karma and Reputation"));
        const auto values = Get();
        const auto toggle = [](const std::string& label, const std::string& help, const char* key, bool on, bool fallback) {
            w::BeginRow(label, on != fallback);
            if (w::Switch("##on", on)) {
                FrameworkToml().Update([&](Document& d) { d.Set(kTable, key, !on); });
                ApplyChange();
            }
            w::EndRow(help);
        };
        toggle(Text("Karma from actions and quests"),
               Text("Karma from quest stages, tracked stats (Murders, Items Stolen, ...), kills and companion affinity events. Scripts that reward karma always work."),
               "bKarma", values.karma, true);
        toggle(Text("Reputation from quests, kills and crimes"),
               Text("Faction reputation from quest stages, kills of faction members and crimes against their towns. Scripts that change reputation always work."),
               "bReputation", values.reputation, true);
        w::Heading(Text("Effects"));
        toggle(Text("Factions turn hostile at bad standing"),
               Text("A faction whose catalog sets a hostility threshold turns hostile to you below it, and back when your standing recovers. Off leaves every faction as its own game made it."),
               "bHostility", values.hostility, false);
        w::Heading(Text("Advanced"));
        float scale = values.scale;
        w::BeginRow(Text("Amount scale"), scale != 1.0F);
        if (w::SliderFloat("##value", scale, 0.1F, 5.0F) && scale != values.scale) {
            FrameworkToml().Update([&](Document& d) { d.Set(kTable, "fScale", scale); });
            ApplyChange();
        }
        w::EndRow(Text("Multiplies every karma and reputation amount from the catalogs, 0.1 to 5."));
        ImGui::EndChild();
    }
};
Page page;
} // namespace

const Values& Get()
{
    {
        const std::scoped_lock guard(cacheLock);
        if (cached) return cache;
    }
    Reload();
    return cache;
}

void RegisterPage()
{
    static bool registered{};
    if (std::exchange(registered, true)) return;
    fusionui::Register(page, { .name = "FusionFrameworkReputation", .settings = true, .settingsLabel = "Karma and Reputation",
                               .settingsIcon = "\xEF\x89\x8E" /* f24e scale-balanced */, .settingsCategory = "Fusion Setup",
                               .settingsReset = [] {
                                   const Values defaults;
                                   FrameworkToml().Update([&](Document& d) {
                                       d.Set(kTable, "bKarma", defaults.karma);
                                       d.Set(kTable, "bReputation", defaults.reputation);
                                       d.Set(kTable, "bHostility", defaults.hostility);
                                       d.Set(kTable, "fScale", defaults.scale);
                                   });
                                   ApplyChange();
                               } });
}

} // namespace fusionframework::reputation::settings
