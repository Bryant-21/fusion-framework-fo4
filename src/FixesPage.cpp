#include "FrameworkToml.h"
#include "archives/ArchiveSettings.h"
#include "fixes/FixSettings.h"
#include "fusionframework/AlternateStart.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Settings.h"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <utility>

namespace fusionframework::perksystem {
void RegisterPage();
}

namespace fusionframework::fixespage {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using config::Document;

void Toggle(bool value, const char* key, const char* label, const char* section = "Fixes")
{
    if (w::Switch(label, value)) FrameworkToml().Update([&](Document& d) { d.Set(section, key, !value); });
}

// A FusionUI.toml [Gamepad] key as a combo of (value, label); an unknown value shows as the first option, the default.
void GamepadChoice(const char* id, const char* key, std::initializer_list<std::pair<const char*, const char*>> options)
{
    auto& store = fusionui::settings::Shared();
    const auto value = store.Load().GetString("Gamepad", key, options.begin()->first);
    const auto* current = options.begin();
    for (const auto& option : options)
        if (value == option.first) current = &option;
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo(id, current->second)) return;
    for (const auto& option : options)
        if (ImGui::Selectable(option.second, &option == current) && &option != current)
            store.Update([&](Document& d) { d.Set("Gamepad", key, option.first); });
    ImGui::EndCombo();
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
        Toggle(fixes.grassShapeRace, "bGrassShapeRace", "Grass shape race on fast grid shifts");
        w::Heading("Interface");
        Toggle(fixes.scaleformFastStrings, "bScaleformFastStrings", "Fast Scaleform strings");
        Toggle(fixes.scaleformFirstInit, "bScaleformFirstInit", "Scaleform first-frame render target");
        w::Heading("World and actors");
        Toggle(fixes.autoCalcHealth, "bAutoCalcHealth", "Auto-calculated health above 32767");
        Toggle(fixes.combatAttackLocation, "bCombatAttackLocation", "Combat attack-location search");
        Toggle(fixes.interiorCoordinateLimit, "bInteriorCoordinateLimit", "Large interior coordinates");
        Toggle(fixes.objectCloth, "bObjectCloth", "Cloth on placed objects and held weapons");
        Toggle(fixes.patrolStartAtNearest, "bPatrolStartAtNearest", "Patrol \"Start At Nearest\"");
        Toggle(fixes.storyConditionScope, "bStoryConditionScope", "Story Manager alias conditions");
        w::Heading("Archives");
        Toggle(formats.starfieldArchives, "bStarfieldArchives", "Starfield BA2 archives", "Archives");
        Toggle(formats.skyrimArchives, "bSkyrimArchives", "Skyrim SE BSA archives", "Archives");
        w::Heading("Precombines");
        Toggle(fixes.precombineOverflowIndex, "bOverflowIndex", "Large precombine mods", "Precombines");
        w::Heading("Gameplay");
        Toggle(toml.GetBool("QuickTrade", "bEnabled", true), "bEnabled", "Quick trade with vendors", "QuickTrade");
        Toggle(toml.GetBool("Bows", "bEnabled", true), "bEnabled", "Elder Scrolls bows and crossbows", "Bows");
        Toggle(toml.GetBool("Bows", "bStagger", true), "bStagger", "Skyrim bow stagger", "Bows");
        Toggle(toml.GetBool("HandCasting", "bEnabled", true), "bEnabled", "Elder Scrolls hand casting", "HandCasting");
        w::Heading("Diagnostics");
        Toggle(toml.GetBool("AnimationBridge", "bTailRestPoseOnly", false), "bTailRestPoseOnly",
               "Converted tails hold their rest pose", "AnimationBridge");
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

class ControllerPage final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkController", { -theme::Px(24), -theme::Px(16) });
        w::Title("Controller");
        w::Muted("Button icons in Fusion menus and hints. The game's own menus always show Xbox buttons.");
        w::Heading("Button icons");
        GamepadChoice("##padGlyphs", "sPadGlyphs", { { "auto", "Match the connected controller" }, { "xbox", "Xbox" }, { "playstation", "PlayStation" } });
        w::Heading("PlayStation icon colours");
        GamepadChoice("##padGlyphColors", "sPadGlyphColors", { { "hud", "HUD colour" }, { "colored", "Controller colours" } });
        w::Muted("Icon colours take effect on the next game launch.");
        ImGui::EndChild();
    }
};
ControllerPage controllerPage;
}

void Register()
{
    fusionui::Register(page, { .name = "FusionFrameworkFixes", .settings = true, .settingsLabel = "Engine Fixes",
                               .settingsIcon = fusionui::modern::icon::Bugs, .settingsCategory = "Fusion" });
    fusionui::Register(newGamePage, { .name = "FusionFrameworkNewGame", .settings = true, .settingsLabel = "New Game",
                                      .settingsIcon = fusionui::modern::icon::Play, .settingsCategory = "Fusion" });
    fusionui::Register(controllerPage, { .name = "FusionFrameworkController", .settings = true, .settingsLabel = "Controller",
                                         .settingsIcon = fusionui::modern::icon::Gamepad, .settingsCategory = "Fusion" });
    perksystem::RegisterPage();
}
}
