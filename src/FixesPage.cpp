#include "FrameworkToml.h"
#include "archives/ArchiveSettings.h"
#include "fixes/FixSettings.h"
#include "fusionframework/AlternateStart.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <algorithm>

namespace fusionframework::fixespage {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using config::Document;

void Toggle(bool value, const char* key, const char* label, const char* section = "Fixes")
{
    if (w::Switch(label, value)) FrameworkToml().Update([&](Document& d) { d.Set(section, key, !value); });
}

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkFixes", { -theme::Px(24), -theme::Px(16) });
        w::Title("Engine Fixes");
        const auto toml = FrameworkToml().Load();
        const auto fixes = fusionfixes::ReadSettings(toml);
        const auto formats = archives::ReadSettings(toml);
        w::Muted("Every switch takes effect on the next game launch.");
        w::Heading("File streamer");
        Toggle(fixes.streamerColdListFix, "bStreamerColdListFix", "Cold list fix");
        Toggle(fixes.streamerAtomicSignal, "bStreamerAtomicSignal", "Atomic read counters");
        Toggle(fixes.streamerTombstoneRebuild, "bStreamerTombstoneRebuild", "Rebuild page-cache table");
        Toggle(fixes.bsFilePrefetchLifetime, "bBSFilePrefetchLifetime", "Prefetch lifetime fix");
        w::Heading("Interface");
        Toggle(fixes.scaleformFastStrings, "bScaleformFastStrings", "Fast Scaleform strings");
        w::Heading("Archives");
        Toggle(formats.starfieldArchives, "bStarfieldArchives", "Starfield BA2 archives", "Archives");
        Toggle(formats.skyrimArchives, "bSkyrimArchives", "Skyrim SE BSA archives", "Archives");
        w::Heading("Precombines");
        Toggle(fixes.precombineOverflowIndex, "bOverflowIndex", "Large precombine mods", "Precombines");
        ImGui::EndChild();
    }
};
Page page;

class NewGamePage final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkNewGame", { -theme::Px(24), -theme::Px(16) });
        w::Title("New Game");
        w::Muted("Applies to the next new game. Existing saves keep their start.");
        w::Heading("Alternate start");
        const auto selected = alternatestart::Selected();
        const auto choices = alternatestart::StartChoices(alternatestart::Registered(), selected);
        const auto current = std::ranges::find(choices, selected, &alternatestart::StartChoice::id);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##start", current->label.c_str())) {
            for (const auto& choice : choices) {
                ImGui::PushID(choice.id.c_str());
                if (ImGui::Selectable(choice.label.c_str(), choice.id == selected) && choice.id != selected)
                    FrameworkToml().Update([&](Document& d) { d.Set("AlternateStart", "sStart", choice.id); });
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        ImGui::EndChild();
    }
};
NewGamePage newGamePage;
}

void Register()
{
    fusionui::Register(page, { .name = "FusionFrameworkFixes", .settings = true, .settingsLabel = "Engine Fixes",
                               .settingsIcon = fusionui::modern::icon::Bugs, .settingsCategory = "Fusion" });
    fusionui::Register(newGamePage, { .name = "FusionFrameworkNewGame", .settings = true, .settingsLabel = "New Game",
                                      .settingsIcon = fusionui::modern::icon::Play, .settingsCategory = "Fusion" });
}
}
