#include "fusionframework/Game.h"
#include "FrameworkToml.h"
#include "archives/ArchiveSettings.h"
#include "fixes/ContactSearch.h"
#include "fixes/FixSettings.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Origins.h"

#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/GameStyle.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/AppearanceCodec.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Settings.h"
#include "kit/Localization.h"
#include "kit/TextFonts.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace fusionframework::backupspage {
void RegisterPage();
}

namespace fusionframework::fixespage {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionui::localization::Text;
using config::Document;

// Each switch's value when the page first drew it: the one the game launched with, since these keys are read once.
std::map<std::string, bool> launched;

bool Toggle(bool value, const char* key, const std::string& label, const std::string& tip, const char* section = "Fixes",
            bool restart = true)
{
    ImGui::PushID(section);
    ImGui::PushID(key);
    const bool changed = w::Switch(label.c_str(), value);
    ImGui::PopID();
    ImGui::PopID();
    if (changed) FrameworkToml().Update([&](Document& d) { d.Set(section, key, !value); });
    w::Tooltip(tip.c_str());
    if (!restart) return changed;
    const bool pending = launched.try_emplace(std::string(section) + '.' + key, value).first->second != value;
    ImGui::SameLine(0, theme::Px(8));
    w::Badge((pending ? Text("Restart pending") : Text("Restart")).c_str(), pending ? w::Tone::Warn : w::Tone::Neutral);
    w::Tooltip(Text("Restart the game for this to work.").c_str());
    return changed;
}

// On and locked, with the mods that need it, while there are any.
void ContactSearch(bool value)
{
    const auto label = Text("Physics freeze with many loose objects");
    const auto& mods = fusionfixes::contactsearch::RequiredBy();
    if (mods.empty()) {
        Toggle(value, "bContactSearch", label, Text("Stops a rare freeze when many loose objects pile up. Only Fallout 4 1.11 has it."));
        return;
    }
    w::Switch(label.c_str(), true, false);
    w::Tooltip(Text("A mod needs this, so it stays on.").c_str());
    ImGui::SameLine(0, theme::Px(8));
    w::Badge(mods);
}

void PhysicsThreads(std::uint32_t value)
{
    const auto tip = Text("May run smoother where very many loose objects move at once, on a processor with 8 or more cores. The game uses 4.");
    ImGui::TextUnformatted(Text("Physics threads").c_str());
    static const auto atLaunch = value;
    ImGui::SameLine(0, theme::Px(8));
    w::Badge((value != atLaunch ? Text("Restart pending") : Text("Restart")).c_str(), value != atLaunch ? w::Tone::Warn : w::Tone::Neutral);
    w::Tooltip(Text("Restart the game for this to work.").c_str());
    float threads = static_cast<float>(std::max(value, 4U));
    if (w::SliderFloat("##iHavokWorkers", threads, 4, 6, "%.0f")) {
        const int chosen = static_cast<int>(std::lround(threads));
        FrameworkToml().Update([&](Document& d) { d.Set("Physics", "iHavokWorkers", chosen > 4 ? chosen : 0); });
    }
    w::Tooltip(tip.c_str());
}

// An unknown value shows as the first option, the default.
void GamepadChoice(const char* id, const char* key, const std::string& tip,
                   std::initializer_list<std::pair<const char*, std::string>> options)
{
    auto& store = fusionui::settings::Shared();
    const auto value = store.LoadShared()->GetString("Gamepad", key, options.begin()->first);
    const auto* current = options.begin();
    for (const auto& option : options)
        if (value == option.first) current = &option;
    ImGui::SetNextItemWidth(-1);
    const bool open = ImGui::BeginCombo(id, current->second.c_str());
    w::Tooltip(tip.c_str());
    if (!open) return;
    for (const auto& option : options)
        if (ImGui::Selectable(option.second.c_str(), &option == current) && &option != current)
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
        w::Title(Text("Engine Fixes"));
        const auto shared = FrameworkToml().LoadShared();
        const auto& toml = *shared;
        const auto fixes = fusionfixes::ReadSettings(toml);
        w::Muted(Text("Switches marked Restart take effect on the next game launch."));
        w::Heading(Text("File streamer"));
        Toggle(fixes.streamerColdListFix, "bStreamerColdListFix", Text("Cold list fix"), Text("Stops a rare crash while the game loads."));
        Toggle(fixes.streamerAtomicSignal, "bStreamerAtomicSignal", Text("Atomic read counters"), Text("Stops the game from sometimes freezing while it loads."));
        Toggle(fixes.streamerTombstoneRebuild, "bStreamerTombstoneRebuild", Text("Rebuild page-cache table"), Text("Keeps loading fast in long play sessions."));
        Toggle(fixes.bsFilePrefetchLifetime, "bBSFilePrefetchLifetime", Text("Prefetch lifetime fix"), Text("Stops a rare crash while the game loads."));
        Toggle(fixes.grassShapeRace, "bGrassShapeRace", Text("Grass shape race on fast grid shifts"), Text("Stops a crash when you move fast or fast travel. Leave it on."));
        w::Heading(Text("Interface"));
        Toggle(fixes.scaleformFastStrings, "bScaleformFastStrings", Text("Fast Scaleform strings"), Text("Makes menus a little faster."));
        Toggle(fixes.scaleformFirstInit, "bScaleformFirstInit", Text("Scaleform first-frame render target"), Text("Stops a crash when the game starts. Leave it on."));
        Toggle(fixes.inputDeviceSwitch, "bInputDeviceSwitch", Text("Keyboard and controller together"), Text("Use your keyboard, mouse or controller at any time. Without it, turning on a controller switches off the keyboard and mouse. Does nothing with Addictol or WattzIO, which have their own."));
        w::Heading(Text("World and actors"));
        Toggle(fixes.autoCalcHealth, "bAutoCalcHealth", Text("Auto-calculated health above 32767"), Text("Very tough enemies keep their full health instead of glitching."));
        Toggle(fixes.collisionMarkerOverlap, "bCollisionMarkerOverlap", Text("Actors placed inside collision markers stay put"), Text("Turrets and bosses stay where they belong instead of being pushed away."));
        Toggle(fixes.combatAttackLocation, "bCombatAttackLocation", Text("Combat attack-location search"), Text("Stops a crash during fights. Leave it on."));
        Toggle(fixes.interiorCoordinateLimit, "bInteriorCoordinateLimit", Text("Large interior coordinates"), Text("In very big indoor areas, things stay where they belong instead of piling up at the door."));
        Toggle(fixes.objectCloth, "bObjectCloth", Text("Cloth on placed objects, held weapons and worn mod parts"), Text("Flags and cloth on objects and gear move properly instead of crashing the game."));
        Toggle(fixes.clothOffScreen, "bClothOffScreen", Text("NPC cloth keeps moving out of view"), Text("Capes and clothes keep moving when you look away, so they don't jump when you look back."));
        Toggle(fixes.musicContinuity, "bMusicContinuity", Text("Music keeps playing across cells with the same music"), Text("Music keeps playing between areas instead of starting over."));
        Toggle(fixes.dialogueConditionScope, "bDialogueConditionScope", Text("Dialogue alias conditions under XDI"), Text("Fixes missing dialogue options in some mods."));
        Toggle(fixes.patrolStartAtNearest, "bPatrolStartAtNearest", Text("Patrol \"Start At Nearest\""), Text("Guards on patrol start walking from the nearest spot."));
        Toggle(fixes.storyConditionScope, "bStoryConditionScope", Text("Story Manager alias conditions"), Text("Fixes some mod quests that never start."));
        Toggle(fixes.closestLocAlias, "bClosestLocAlias", Text("Quest locations \"closest to\" nowhere"), Text("Test feature. Stops a crash when a mod quest such as Sim Settlements 2 starts where you have no location."));
        ContactSearch(fixes.contactSearch);
        PhysicsThreads(fixes.havokWorkers);
        w::Heading(Text("Precombines"));
        Toggle(fixes.precombineOverflowIndex, "bOverflowIndex", Text("Large precombine mods"), Text("Test feature. Stops a crash at startup with some very big mods."), "Precombines");
        w::Heading(Text("Diagnostics"));
        Toggle(toml.GetBool("AnimationBridge", "bTailRestPoseOnly", false), "bTailRestPoseOnly",
               Text("Converted tails hold their rest pose"), Text("For testing only. Leave it off."), "AnimationBridge", false);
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
        w::Title(Text("Features"));
        const auto shared = FrameworkToml().LoadShared();
        const auto& toml = *shared;
        const auto formats = archives::ReadSettings(toml);
        w::Muted(Text("Switches marked Restart take effect on the next game launch."));
        w::Heading(Text("Gameplay"));
        Toggle(toml.GetBool("QuickTrade", "bEnabled", true), "bEnabled", Text("Quick trade with vendors"), Text("Trade with shop owners straight away, without talking first."), "QuickTrade");
        Toggle(toml.GetBool("BattleMusic", "bEnabled", true), "bEnabled", Text("Converted worlds' own combat music"), Text("Places from other games play their own fight music."), "BattleMusic");
        Toggle(toml.GetBool("LoadScreens", "bEnabled", true), "bEnabled", Text("Converted worlds' own loading screens"), Text("Places from other games show their own loading screens."), "LoadScreens");
        Toggle(toml.GetBool("ModelSwaps", "bEnabled", true), "bEnabled", Text("Skin mods swap weapon and armor meshes"), Text("Weapon and armor skins from mods change how your gear looks."), "ModelSwaps");
        Toggle(toml.GetBool("DenseLand", "bEnabled", true), "bEnabled", Text("Dense land"), Text("Worlds that come with a terrain file get smoother, more detailed ground. Fusion Shaders draws it when installed."), "DenseLand");
        w::Heading(Text("Elder Scrolls"));
        Toggle(toml.GetBool("Bows", "bEnabled", true), "bEnabled", Text("Bows and crossbows"), Text("Bows and crossbows from Elder Scrolls mods work properly."), "Bows");
        Toggle(toml.GetBool("Bows", "bStagger", true), "bStagger", Text("Skyrim bow stagger"), Text("Arrows can knock enemies off balance, like in Skyrim."), "Bows");
        Toggle(toml.GetBool("HandCasting", "bEnabled", true), "bEnabled", Text("Hand casting"), Text("Cast spells from your hands, like in Elder Scrolls games."), "HandCasting");
        if (Toggle(toml.GetBool("Origins", "bRacialAbilities", false), "bRacialAbilities", Text("Racial abilities"), Text("Your character's race gives its own abilities, like a Nord's resistance to frost."), "Origins", false))
            F4SE::GetTaskInterface()->AddTask([] { origins::Refresh(); });
        w::Heading(Text("Archives"));
        Toggle(formats.starfieldArchives, "bStarfieldArchives", Text("Starfield BA2 archives"), Text("Only turn this on if a mod tells you to."), "Archives");
        Toggle(formats.skyrimArchives, "bSkyrimArchives", Text("Skyrim SE BSA archives"), Text("Only turn this on if a mod tells you to."), "Archives");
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
        w::Title(Text("New Game"));
        w::Muted(Text("Applies to the next new game. Existing saves keep their start."));
        w::Heading(Text("Alternate start"));
        const auto selected = alternatestart::Selected();
        const auto choices = alternatestart::StartChoices(alternatestart::Registered(), selected);
        const auto current = std::ranges::find(choices, selected, &alternatestart::StartChoice::id);
        ImGui::SetNextItemWidth(-1);
        const bool startOpen = ImGui::BeginCombo("##start", Text(current->label).c_str());
        w::Tooltip(Text("Pick how a new game begins. Your saves don't change.").c_str());
        if (startOpen) {
            for (const auto& choice : choices) {
                ImGui::PushID(choice.id.c_str());
                if (ImGui::Selectable(Text(choice.label).c_str(), choice.id == selected) && choice.id != selected)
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
        w::Title(Text("Controller"));
        w::Heading(Text("Cursor speed"));
        // Shown as a percentage of the default multiplier, 1.5.
        static float percent = 0;
        static bool editing = false;
        if (!editing) percent = fusionui::common::PointerMultiplier() / 1.5F * 100.0F;
        ImGui::SetNextItemWidth(-1);
        w::SliderFloat("##cursorSpeed", percent, 35.0F, 265.0F, "%.0f%%");
        editing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) fusionui::common::SetPointerMultiplier(percent / 100.0F * 1.5F);
        w::Tooltip(Text("How fast the controller moves the cursor in Fusion menus. The mouse follows your Windows pointer speed.").c_str());
        w::Heading(Text("Button prompts"));
        GamepadChoice("##buttonPrompts", "sButtonPrompts", Text("Show controller or keyboard buttons in every Fusion menu and hint. Automatic shows the device you used last, or what WattzIO or Addictol picks. Your controller, keyboard and mouse all keep working. Menus Fallout 4 draws itself ignore this choice."), { { "auto", Text("Automatic") }, { "controller", Text("Controller") }, { "keyboard", Text("Keyboard and mouse") } });
        w::Heading(Text("Button icons"));
        w::Muted(Text("Button icons in Fusion menus and hints. The game's own menus always show Xbox buttons."));
        GamepadChoice("##padGlyphs", "sPadGlyphs", Text("Pick which controller buttons are shown."), { { "auto", Text("Match the connected controller") }, { "xbox", Text("Xbox") }, { "playstation", Text("PlayStation") } });
        w::Heading(Text("PlayStation icon colours"));
        GamepadChoice("##padGlyphColors", "sPadGlyphColors", Text("Pick the colour of PlayStation buttons."), { { "hud", Text("HUD colour") }, { "colored", Text("Controller colours") } });
        w::Muted(Text("Icon colours take effect on the next game launch."));
        ImGui::EndChild();
    }
};
ControllerPage controllerPage;

template <std::size_t N>
bool StyleChoice(const char* id, std::string& value, const std::array<fusionui::gamestyle::Option, N>& options)
{
    const auto* current = &options.front();
    for (const auto& option : options)
        if (value == option.value) current = &option;
    ImGui::SetNextItemWidth(-1);
    if (!ImGui::BeginCombo(id, Text(current->label).c_str())) return false;
    bool changed = false;
    for (const auto& option : options)
        if (ImGui::Selectable(Text(option.label).c_str(), &option == current) && &option != current) {
            value = option.value;
            changed = true;
        }
    ImGui::EndCombo();
    return changed;
}

class StylePage final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        namespace gs = fusionui::gamestyle;
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkStyle", { -theme::Px(24), -theme::Px(16) });
        w::Title(Text("Style"));
        w::Muted(Text("The look of every Fusion window: the HUD, the map, the gameplay menus and these settings. Automatic: the HUD, the map and these settings follow the converted game whose world you are in, then the Pip-Boy you wear, else Fallout 76; tool windows draw in Modern. Any window can keep its own theme from its quick settings."));
        auto choice = gs::Saved();
        const auto before = choice;
        w::Heading(Text("Style"));
        StyleChoice("##style", choice.style, gs::kStyles);
        if (w::Switch(Text("Follow the worn Pip-Boy (Automatic)").c_str(), choice.followsPipboy)) choice.followsPipboy = !choice.followsPipboy;
        w::Tooltip(Text("Menus change their look to match your Pip-Boy.").c_str());
        w::Heading(Text("Color scheme"));
        StyleChoice("##scheme", choice.colorScheme, gs::kColorSchemes);
        w::Tooltip(Text("Custom: your own colors for everything Fusion draws.").c_str());
        if (choice.colorScheme == fusionui::uicolors::kSchemeName) fusionui::uicolors::Editor();
        w::Heading(Text("Colorblind"));
        if (auto colorblind = fusionui::colorblind::Saved(); StyleChoice("##colorblind", colorblind, gs::kColorblindModes))
            fusionui::colorblind::Save(colorblind);
        w::Tooltip(Text("Enemies, friends, quests and map locations in colors every color vision tells apart, in the HUD and the map. Your HUD color and color scheme stay.").c_str());
        w::Heading(Text("Highlight color"));
        bool automatic = gs::ParseHighlight(choice.highlight) == 0;
        const bool highlightClicked = w::Switch(Text("Automatic (a darker shade of the HUD color)").c_str(), automatic);
        w::Tooltip(Text("Turn this off to pick your own highlight colour.").c_str());
        if (highlightClicked) {
            automatic = !automatic;
            choice.highlight = automatic ? "auto" : "E18F1B";
        }
        if (!automatic) {
            const auto c = gs::ParseHighlight(choice.highlight);
            std::array rgb{ (c >> IM_COL32_R_SHIFT & 0xFF) / 255.0F, (c >> IM_COL32_G_SHIFT & 0xFF) / 255.0F, (c >> IM_COL32_B_SHIFT & 0xFF) / 255.0F };
            if (w::ColorChooser("##highlight", rgb, { 225 / 255.0F, 143 / 255.0F, 27 / 255.0F }, false))
                choice.highlight = std::format("{:02X}{:02X}{:02X}", std::lround(rgb[0] * 255), std::lround(rgb[1] * 255), std::lround(rgb[2] * 255));
        }
        if (choice != before) gs::Save(choice);
        FontChoice();
        SettingsWindowTheme();
        ImGui::EndChild();
    }

private:
    // Read once per launch (common::LaunchFont): windows keep the fonts they were built with.
    static void FontChoice()
    {
        namespace fo = fusionui::core::fontoverride;
        using fusionui::localization::Format;
        const std::string section{ fusionui::gamestyle::kSection };
        auto& store = fusionui::settings::Shared();
        const auto shared = store.LoadShared();
        const auto& doc = *shared;
        const auto saved = doc.GetString(section, fo::kFileKey, "");
        const auto savedScale = fo::ClampScale(doc.GetFloat(section, fo::kScaleKey, 1.0));
        w::Heading(Text("Font"));
        w::Muted(Text("Put .ttf or .otf font files in Data/Interface/Fusion/Fonts to pick them here. Letters a font lacks come from the style's own fonts."));
        const auto styleFonts = Text("Style's own fonts");
        ImGui::SetNextItemWidth(-1);
        const bool open = ImGui::BeginCombo("##font", saved.empty() ? styleFonts.c_str() : saved.c_str());
        w::Tooltip(Text("Pick the font of every Fusion window: the HUD, the map, the menus and these settings.").c_str());
        if (open) {
            if (ImGui::Selectable(styleFonts.c_str(), saved.empty()) && !saved.empty())
                store.Update([&](Document& d) { d.Set(section, fo::kFileKey, std::string()); });
            for (const auto& name : fo::List(fo::FontDir(fusionui::AssetDir())))
                if (ImGui::Selectable(name.c_str(), name == saved) && name != saved)
                    store.Update([&](Document& d) { d.Set(section, fo::kFileKey, name); });
            ImGui::EndCombo();
        }
        if (!saved.empty()) {
            ImGui::TextUnformatted(Text("Font size").c_str());
            // Saved when the drag ends, not on every frame of it.
            static std::optional<float> dragging;
            float percent = dragging.value_or(savedScale * 100.0F);
            if (w::SliderFloat("##fontScale", percent, fo::kMinScale * 100.0F, fo::kMaxScale * 100.0F, "%.0f%%")) dragging = percent;
            if (ImGui::IsItemDeactivatedAfterEdit() && dragging) {
                store.Update([&](Document& d) { d.Set(section, fo::kScaleKey, static_cast<double>(std::round(*dragging) / 100.0F)); });
                dragging.reset();
            }
            w::Tooltip(Text("Makes your font bigger or smaller. Letters from the style's own fonts keep their size.").c_str());
        }
        const auto& atLaunch = fusionui::common::LaunchFont();
        if (saved != atLaunch.name || std::abs(savedScale - atLaunch.scale) > 0.001F) {
            w::Badge(Text("Restart pending"), w::Tone::Warn);
            w::Tooltip(Text("Restart the game for this to work.").c_str());
        } else {
            switch (atLaunch.status) {
            case fo::Status::Missing:
                w::Callout(Format("{} is not in Data/Interface/Fusion/Fonts. Fusion windows use the style's own fonts.", atLaunch.name));
                break;
            case fo::Status::Unreadable:
                w::Callout(Format("{} could not be read as a font. Fusion windows use the style's own fonts.", atLaunch.name));
                break;
            case fo::Status::NoLatin:
                w::Callout(Format("{} has no Latin letters or digits. Fusion windows use the style's own fonts.", atLaunch.name));
                break;
            default: break;
            }
        }
        w::Muted(Text("The font takes effect on the next game launch."));
    }

    // The same key as the Fusion Settings window's quick-settings theme, so the two pickers always agree.
    static void SettingsWindowTheme()
    {
        w::Heading(Text("Fusion Settings window"));
        const auto section = fusionui::modern::appearance::Section("FUSIONUI_Settings");
        auto& store = fusionui::settings::Shared();
        const auto own = store.LoadShared()->GetString(section, "Theme", "");
        const auto family = fusionui::modern::appearance::ParseFamily(own);
        const std::string shown = own.empty() ? Text("Follow HUD style") : Text(theme::FamilyLabel(family));
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##settingsTheme", shown.c_str())) {
            if (ImGui::Selectable(Text("Follow HUD style").c_str(), own.empty()) && !own.empty())
                store.Update([&](auto& d) { d.Remove(section, "Theme"); });
            for (const auto& info : theme::Families)
                if (ImGui::Selectable(Text(info.label).c_str(), !own.empty() && info.family == family))
                    store.Update([&](auto& d) { d.Set(section, "Theme", std::string(info.name)); });
            ImGui::EndCombo();
        }
    }
};
StylePage stylePage;
}

void Register()
{
    fusionui::Register(page, { .name = "FusionFrameworkFixes", .settings = true, .settingsLabel = "Engine Fixes",
                               .settingsIcon = fusionui::modern::icon::Bugs, .settingsCategory = "Fusion Setup" });
    fusionui::Register(featuresPage, { .name = "FusionFrameworkFeatures", .settings = true, .settingsLabel = "Features",
                                       .settingsIcon = fusionui::modern::icon::Plugin, .settingsCategory = "Fusion Setup" });
    // Conversions register their starts at plugin load, so the list is complete before the host asks for pages.
    if (!alternatestart::Registered().empty())
        fusionui::Register(newGamePage, { .name = "FusionFrameworkNewGame", .settings = true, .settingsLabel = "New Game",
                                          .settingsIcon = fusionui::modern::icon::Play, .settingsCategory = "Fusion Setup" });
    fusionui::Register(controllerPage, { .name = "FusionFrameworkController", .settings = true, .settingsLabel = "Controller",
                                         .settingsIcon = fusionui::modern::icon::Gamepad, .settingsCategory = "Fusion Setup" });
    fusionui::Register(stylePage, { .name = "FusionFrameworkStyle", .settings = true, .settingsLabel = "Style",
                                    .settingsIcon = fusionui::modern::icon::Palette, .settingsCategory = "Fusion Setup" });
    backupspage::RegisterPage();
}
}
