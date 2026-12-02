#include "FrameworkToml.h"
#include "archives/ArchiveSettings.h"
#include "fixes/FixSettings.h"
#include "fusionframework/AlternateStart.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Settings.h"
#include "kit/Localization.h"

#include <algorithm>
#include <initializer_list>
#include <map>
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

// Each switch's value when the page first drew it: the one the game launched with, since these keys are read once.
std::map<std::string, bool> launched;

void Toggle(bool value, const char* key, const char* label, const char* section = "Fixes", bool restart = true)
{
    if (w::Switch(fusionui::localization::Text(label).c_str(), value)) FrameworkToml().Update([&](Document& d) { d.Set(section, key, !value); });
    if (!restart) return;
    const bool pending = launched.try_emplace(std::string(section) + '.' + key, value).first->second != value;
    ImGui::SameLine(0, theme::Px(8));
    w::Badge(fusionui::localization::Text(pending ? "Restart pending" : "Restart").c_str(), pending ? w::Tone::Warn : w::Tone::Neutral);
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
    if (!ImGui::BeginCombo(id, fusionui::localization::Text(current->second).c_str())) return;
    for (const auto& option : options)
        if (ImGui::Selectable(fusionui::localization::Text(option.second).c_str(), &option == current) && &option != current)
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
        w::Title(fusionui::localization::Text("Engine Fixes"));
        const auto toml = FrameworkToml().Load();
        const auto fixes = fusionfixes::ReadSettings(toml);
        w::Muted(fusionui::localization::Text("Switches marked Restart take effect on the next game launch."));
        w::Heading(fusionui::localization::Text("File streamer"));
        Toggle(fixes.streamerColdListFix, "bStreamerColdListFix", "Cold list fix");
        Toggle(fixes.streamerAtomicSignal, "bStreamerAtomicSignal", "Atomic read counters");
        Toggle(fixes.streamerTombstoneRebuild, "bStreamerTombstoneRebuild", "Rebuild page-cache table");
        Toggle(fixes.bsFilePrefetchLifetime, "bBSFilePrefetchLifetime", "Prefetch lifetime fix");
        Toggle(fixes.grassShapeRace, "bGrassShapeRace", "Grass shape race on fast grid shifts");
        w::Heading(fusionui::localization::Text("Interface"));
        Toggle(fixes.scaleformFastStrings, "bScaleformFastStrings", "Fast Scaleform strings");
        Toggle(fixes.scaleformFirstInit, "bScaleformFirstInit", "Scaleform first-frame render target");
        w::Heading(fusionui::localization::Text("World and actors"));
        Toggle(fixes.autoCalcHealth, "bAutoCalcHealth", "Auto-calculated health above 32767");
        Toggle(fixes.collisionMarkerOverlap, "bCollisionMarkerOverlap", "Actors placed inside collision markers stay put");
        Toggle(fixes.combatAttackLocation, "bCombatAttackLocation", "Combat attack-location search");
        Toggle(fixes.interiorCoordinateLimit, "bInteriorCoordinateLimit", "Large interior coordinates");
        Toggle(fixes.objectCloth, "bObjectCloth", "Cloth on placed objects, held weapons and worn mod parts");
        Toggle(fixes.clothOffScreen, "bClothOffScreen", "NPC cloth keeps moving out of view");
        Toggle(fixes.musicContinuity, "bMusicContinuity", "Music keeps playing across cells with the same music");
        Toggle(fixes.dialogueConditionScope, "bDialogueConditionScope", "Dialogue alias conditions under XDI");
        Toggle(fixes.patrolStartAtNearest, "bPatrolStartAtNearest", "Patrol \"Start At Nearest\"");
        Toggle(fixes.storyConditionScope, "bStoryConditionScope", "Story Manager alias conditions");
        w::Heading(fusionui::localization::Text("Precombines"));
        Toggle(fixes.precombineOverflowIndex, "bOverflowIndex", "Large precombine mods", "Precombines");
        w::Heading(fusionui::localization::Text("Diagnostics"));
        Toggle(toml.GetBool("AnimationBridge", "bTailRestPoseOnly", false), "bTailRestPoseOnly",
               "Converted tails hold their rest pose", "AnimationBridge", false);
        ImGui::EndChild();
    }
};
Page page;

class FeaturesPage final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkFeatures", { -theme::Px(24), -theme::Px(16) });
        w::Title(fusionui::localization::Text("Features"));
        const auto toml = FrameworkToml().Load();
        const auto formats = archives::ReadSettings(toml);
        w::Muted(fusionui::localization::Text("Switches marked Restart take effect on the next game launch."));
        w::Heading(fusionui::localization::Text("Gameplay"));
        Toggle(toml.GetBool("QuickTrade", "bEnabled", true), "bEnabled", "Quick trade with vendors", "QuickTrade");
        Toggle(toml.GetBool("BattleMusic", "bEnabled", true), "bEnabled", "Converted worlds' own combat music", "BattleMusic");
        Toggle(toml.GetBool("ModelSwaps", "bEnabled", true), "bEnabled", "Skin mods swap weapon and armor meshes", "ModelSwaps");
        w::Heading(fusionui::localization::Text("Elder Scrolls"));
        Toggle(toml.GetBool("Bows", "bEnabled", true), "bEnabled", "Bows and crossbows", "Bows");
        Toggle(toml.GetBool("Bows", "bStagger", true), "bStagger", "Skyrim bow stagger", "Bows");
        Toggle(toml.GetBool("HandCasting", "bEnabled", true), "bEnabled", "Hand casting", "HandCasting");
        w::Heading(fusionui::localization::Text("Archives"));
        Toggle(formats.starfieldArchives, "bStarfieldArchives", "Starfield BA2 archives", "Archives");
        Toggle(formats.skyrimArchives, "bSkyrimArchives", "Skyrim SE BSA archives", "Archives");
        ImGui::EndChild();
    }
};
FeaturesPage featuresPage;

class NewGamePage final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkNewGame", { -theme::Px(24), -theme::Px(16) });
        w::Title(fusionui::localization::Text("New Game"));
        w::Muted(fusionui::localization::Text("Applies to the next new game. Existing saves keep their start."));
        w::Heading(fusionui::localization::Text("Alternate start"));
        const auto selected = alternatestart::Selected();
        const auto choices = alternatestart::StartChoices(alternatestart::Registered(), selected);
        const auto current = std::ranges::find(choices, selected, &alternatestart::StartChoice::id);
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##start", current->label.c_str())) {
            for (const auto& choice : choices) {
                ImGui::PushID(choice.id.c_str());
                if (ImGui::Selectable(fusionui::localization::Text(choice.label).c_str(), choice.id == selected) && choice.id != selected)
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
        w::Title(fusionui::localization::Text("Controller"));
        w::Muted(fusionui::localization::Text("Button icons in Fusion menus and hints. The game's own menus always show Xbox buttons."));
        w::Heading(fusionui::localization::Text("Button icons"));
        GamepadChoice("##padGlyphs", "sPadGlyphs", { { "auto", "Match the connected controller" }, { "xbox", "Xbox" }, { "playstation", "PlayStation" } });
        w::Heading(fusionui::localization::Text("PlayStation icon colours"));
        GamepadChoice("##padGlyphColors", "sPadGlyphColors", { { "hud", "HUD colour" }, { "colored", "Controller colours" } });
        w::Muted(fusionui::localization::Text("Icon colours take effect on the next game launch."));
        ImGui::EndChild();
    }
};
ControllerPage controllerPage;
}

void Register()
{
    fusionui::Register(page, { .name = "FusionFrameworkFixes", .settings = true, .settingsLabel = "Engine Fixes",
                               .settingsIcon = fusionui::modern::icon::Bugs, .settingsCategory = "Fusion" });
    fusionui::Register(featuresPage, { .name = "FusionFrameworkFeatures", .settings = true, .settingsLabel = "Features",
                                       .settingsIcon = fusionui::modern::icon::Plugin, .settingsCategory = "Fusion" });
    fusionui::Register(newGamePage, { .name = "FusionFrameworkNewGame", .settings = true, .settingsLabel = "New Game",
                                      .settingsIcon = fusionui::modern::icon::Play, .settingsCategory = "Fusion" });
    fusionui::Register(controllerPage, { .name = "FusionFrameworkController", .settings = true, .settingsLabel = "Controller",
                                         .settingsIcon = fusionui::modern::icon::Gamepad, .settingsCategory = "Fusion" });
    perksystem::RegisterPage();
}
}
