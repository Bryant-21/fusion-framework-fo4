#include "fusionframework/Game.h"
#include "FrameworkToml.h"
#include "archives/ArchiveSettings.h"
#include "fixes/ContactSearch.h"
#include "fixes/FixSettings.h"
#include "fixes/HandlePool.h"
#include "fixes/HandlePoolRules.h"
#include "fixes/GameLimits.h"
#include "lightlod/LightLOD.h"
#include "loadscreens/LoadScreensRules.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Origins.h"

#include "fusionui/Common.h"
#include "fusionui/FusionUI.h"
#include "fusionui/GameStyle.h"
#include "fusionui/Paths.h"
#include "fusionui/Settings.h"
#include "fusionui/Tasks.h"
#include "fusionui/modern/AppearanceCodec.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Settings.h"
#include "kit/Localization.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <initializer_list>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fusionframework::alternatestart {
std::string Chosen();
std::string SwitchedOff(std::string_view id);
}

namespace fusionframework::backupspage {
void RegisterPage();
}

namespace fusionframework::weather {
void RegisterPage();
}

namespace fusionframework::worldlimits {
void Refresh();
}

namespace fusionframework::talkdistance {
void Apply();
}

namespace fusionframework::fixespage {
namespace {
namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;
using fusionui::localization::Text;
using config::Document;

// Each switch's value when the page first drew it: the one the game launched with, since these keys are read once.
std::map<std::string, bool> launched;

// While set, the Engine Fixes pages name their settings for the search here instead of drawing them.
std::vector<fusionui::SettingsEntry>* listing = nullptr;
std::string listingSection;

bool Listed(const std::string& label, const std::string& tip)
{
    if (!listing) return false;
    listing->push_back({ label, listingSection, tip, {} });
    return true;
}

void Section(const std::string& title)
{
    listingSection = title;
    if (!listing) w::Heading(title);
}

bool Toggle(bool value, const char* key, const std::string& label, const std::string& tip, const char* section = "Fixes",
            bool restart = true)
{
    const bool atLaunch = launched.try_emplace(std::string(section) + '.' + key, value).first->second;
    if (Listed(label, tip)) return false;
    ImGui::PushID(section);
    ImGui::PushID(key);
    const bool changed = w::Switch(label.c_str(), value);
    ImGui::PopID();
    ImGui::PopID();
    if (changed) FrameworkToml().Update([&](Document& d) { d.Set(section, key, !value); });
    w::Tooltip(tip.c_str());
    if (!restart) return changed;
    const bool pending = atLaunch != value;
    ImGui::SameLine(0, theme::Px(8));
    w::Badge((pending ? Text("Restart pending") : Text("Restart")).c_str(), pending ? w::Tone::Warn : w::Tone::Neutral);
    w::Tooltip(Text("Restart the game for this to work.").c_str());
    return changed;
}

// After a switch: names a loaded mod that fixes the same thing.
void SameFix(std::initializer_list<const wchar_t*> dlls, const std::string& mod)
{
    if (listing) return;
    if (std::ranges::none_of(dlls, [](const wchar_t* dll) { return ::GetModuleHandleW(dll) != nullptr; })) return;
    ImGui::SameLine(0, theme::Px(8));
    w::Badge(mod.c_str(), w::Tone::Warn);
    w::Tooltip(fusionui::localization::Format("{} is installed and fixes the same thing. Both can run; you only need one.", mod).c_str());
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
    const auto tip = Text("A mod needs this, so it stays on.");
    if (Listed(label, tip)) return;
    w::Switch(label.c_str(), true, false);
    w::Tooltip(tip.c_str());
    ImGui::SameLine(0, theme::Px(8));
    w::Badge(mods);
}

void TinyObjects(const Document& toml)
{
    const auto label = Text("Skip tiny objects");
    const auto tip = Text("Test feature. Things smaller than this many pixels are not drawn. 0 draws everything, 16 is hard to notice.");
    if (Listed(label, tip)) return;
    ImGui::TextUnformatted(label.c_str());
    float pixels = static_cast<float>(toml.GetInt("Fixes", "iSkipTinyObjects", 0));
    if (w::SliderFloat("##iSkipTinyObjects", pixels, 0, 64, "%.0f"))
        FrameworkToml().Update([&](Document& d) { d.Set("Fixes", "iSkipTinyObjects", static_cast<int>(std::lround(pixels))); });
    w::Tooltip(tip.c_str());
}

void PhysicsThreads(std::uint32_t value)
{
    const auto tip = Text("May run smoother where very many loose objects move at once, on a processor with 8 or more cores. The game uses 4.");
    static const auto atLaunch = value;
    if (Listed(Text("Physics threads"), tip)) return;
    ImGui::TextUnformatted(Text("Physics threads").c_str());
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

// [Companions] fTalkDistance in game units, shown in metres like Fusion HUD's distances; 0 keeps the game's own reach.
void TalkDistance(const Document& toml)
{
    constexpr float kMetres = 0.0142875F, kMin = 150, kMax = 4000, kFirst = 700;
    const auto tip = Text("How far away a companion or follower still shows their Talk prompt, to start dialogue, when you point near them. Command mode keeps the game's reach, so you can still send them far away.");
    const auto units = static_cast<float>(toml.GetFloat("Companions", "fTalkDistance", 0.0));
    const auto save = [](float value) {
        FrameworkToml().Update([&](Document& d) { d.Set("Companions", "fTalkDistance", value); });
        fusionui::QueueGameTask([] { talkdistance::Apply(); });
    };
    w::Heading(Text("Companion talk distance"));
    if (w::Switch(Text("Use the game's distance").c_str(), units <= 0)) save(units > 0 ? 0.0F : kFirst);
    w::Tooltip(tip.c_str());
    if (units <= 0) return;
    static float metres = 0;
    static bool editing = false;
    if (!editing) metres = units * kMetres;
    ImGui::SetNextItemWidth(-1);
    w::SliderFloat("##talkDistance", metres, kMin * kMetres, kMax * kMetres, "%.0f m");
    editing = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) save(std::round(metres / kMetres));
    w::Tooltip(tip.c_str());
}

void HandleWatch(const fusionfixes::Settings& fixes)
{
    namespace pool = fusionfixes::handlepool;
    Section(Text("The game's limits"));
    Toggle(fixes.handleWatch, "bHandleWatch", Text("Warn before one of the game's limits is reached"),
           Text("The game can hold 2,097,152 objects. Very large mod lists and long sessions can use them up, and then objects go missing and the game crashes. Also warns when a mod keeps too many references to the player, and at 90% of the limits below."),
           "Fixes", false);
    if (listing) return;
    for (const auto& row : fusionfixes::limits::Read()) {
        const auto line = fusionui::localization::Format("{}: {} of {}", fusionfixes::limits::Name(row.table), row.used, row.limit);
        w::Muted(row.harmless && row.used > row.limit ? line + " " + Text("(sets share numbers, which is fine)") : line);
    }
    if (const auto references = pool::PlayerReferences())
        w::Muted(fusionui::localization::Format("{}: {} of {}", Text("References to the player"), references, pool::kCountMask));
    if (pool::LayoutChanged()) {
        w::Muted(Text("Not counted: another mod, such as Addictol with bRefExtended, has changed this limit."));
        return;
    }
    if (!fixes.handleWatch) return;
    const auto used = pool::Used();
    w::Muted(used ? fusionui::localization::Format("Object handles: {} of {} ({}%)", used, pool::kPoolSize, pool::Percent(used)) : Text("Counted once a game is loaded."));
    ImGui::TextUnformatted(Text("Warn when this much is in use").c_str());
    int percent = fixes.handleWarnPercent;
    ImGui::SetNextItemWidth(-1);
    if (w::SliderInt("##iHandleWarnPercent", percent, 50, 99, "%d%%"))
        FrameworkToml().Update([&](Document& d) { d.Set("Fixes", "iHandleWarnPercent", percent); });
}

void LightLODSettings(const Document& toml)
{
    const auto label = Text("Lights of far places");
    const auto tip = Text("At night, lamps too far away for the game to draw glow in the distance, where a mod joins several worlds.");
    if (lightlod::Attached()) {
        w::Switch(label.c_str(), true, false);
        w::Tooltip(Text("Fusion Shaders draws them. Change them on its Light LOD page.").c_str());
        ImGui::SameLine(0, theme::Px(8));
        w::Badge("Fusion Shaders");
        return;
    }
    constexpr lightlod::Settings defaults;
    const bool on = toml.GetBool("LightLOD", "bEnabled", defaults.enabled);
    if (Toggle(on, "bEnabled", label, tip, "LightLOD", false)) lightlod::ReadSettings();
    if (!on) return;
    const auto slider = [&](const char* key, const std::string& name, const std::string& help, float fallback, lightlod::Range range, float unit, const char* format) {
        static std::map<std::string, float> edited;
        const auto editing = edited.find(key);
        float value = editing != edited.end() ? editing->second : static_cast<float>(toml.GetFloat("LightLOD", key, fallback)) * unit;
        ImGui::TextUnformatted(name.c_str());
        ImGui::SetNextItemWidth(-1);
        w::SliderFloat((std::string("##lightlod") + key).c_str(), value, range.min * unit, range.max * unit, format);
        if (ImGui::IsItemActive()) edited[key] = value;
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            FrameworkToml().Update([&](Document& d) { d.Set("LightLOD", key, value / unit); });
            lightlod::ReadSettings();
        }
        if (!ImGui::IsItemActive()) edited.erase(key);
        w::Tooltip(help.c_str());
    };
    slider("fBrightness", Text("Brightness of far lights"), Text("How brightly far lights glow."), defaults.brightness, lightlod::kBrightnessRange, 1, "%.2f");
    slider("fSize", Text("Size of far lights"), Text("How large the glow around a far light is."), defaults.size, lightlod::kSizeRange, 1, "%.2f");
    slider("fMaxDistance", Text("Distance of far lights"), Text("How far away lights still show. A mod that joins worlds can show its own further away."),
           defaults.maxDistance, lightlod::kMaxDistanceRange, 0.0142875F / 1000, "%.1f km");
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

void Crashes([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("While you play"));
    Toggle(fixes.looseItemCollision, "bLooseItemCollision", Text("Crash from loose items"), Text("Stops the most common crash of the game: one of two identical items, such as cigarette cartons, unloads and the other one moves. Leave it on."));
    Toggle(fixes.missingCollision, "bMissingCollision", Text("Crash near a broken model"), Text("Stops a crash when you come near an object of a mod whose collision data the game cannot read. Leave it on."));
    Toggle(fixes.mergedScenery, "bMergedScenery", Text("Crash where merged scenery is incomplete"), Text("Stops crashes near places where files of a mod's merged scenery are missing. You see a gap there instead. A damaged visibility file no longer makes things vanish around you. Leave it on."));
    Toggle(fixes.brokenFiles, "bBrokenFiles", Text("Crashes from broken mod files"), Text("A missing shell casing, a damaged model or a cut-off material no longer crashes the game. The log names the file. Leave it on."));
    Toggle(fixes.pathAndPowerGuards, "bPathAndPowerGuards", Text("Crash on walking routes and settlement power"), Text("Stops rare crashes when you save, when NPCs look for a way, when doors load, and when a settlement counts its power. Leave it on."));
    Toggle(fixes.worldCrashes, "bWorldCrashes", Text("Crashes from lost and misplaced objects"), Text("Stops crashes and freezes from objects a mod broke, a player thrown out of the map, things moved out of water and quests that stop while they load. Leave it on."));
    Toggle(fixes.drawPackets, "bDrawPackets", Text("Crash from a wrongly marked model"), Text("Stops crashes with mods whose models are marked as having bones but have none, or the other way round. Leave it on."));
    Toggle(fixes.peopleCrashes, "bPeopleCrashes", Text("Crashes with people and creatures"), Text("Stops crashes from physics hair, killed ant swarms, power armor, spells without a projectile and ricochets. Leave it on."));
    Toggle(fixes.animationSets, "bAnimationSets", Text("Crash with many kinds of armed people"), Text("Stops a crash when very many different people, creatures and weapons are around you at once. Leave it on."));
    Toggle(fixes.combatAttackLocation, "bCombatAttackLocation", Text("Combat attack-location search"), Text("Stops a crash during fights. Leave it on."));
    Toggle(fixes.attachPoints, "bAttachPoints", Text("Crash at the workbench from broken mods"), Text("Stops a crash when a weapon or armor has a part that names an attach point no plugin has. The log file names the part and its plugin. Leave it on."));
    Toggle(fixes.handPoses, "bHandPoses", Text("Crash from weapon mods with hand poses"), Text("Stops a crash when a weapon is drawn. With the same mods it came after some restarts of Windows and not after others. Leave it on."));
    Toggle(fixes.spellPreload, "bSpellPreload", Text("Crash from readied spells"), Text("Stops a crash when you or an NPC readies a spell that shoots something, as in converted Skyrim."));
    Toggle(fixes.wetnessMaterialFlag, "bWetnessMaterialFlag", Text("Crash from wet materials"), Text("Stops a crash when a material has wetness reflections but no environment map. Mostly seen with Addictol."));
    Toggle(fixes.objectCloth, "bObjectCloth", Text("Cloth on placed objects, held weapons and worn mod parts"), Text("Flags and cloth on objects and gear move properly instead of crashing the game."));
    Toggle(fixes.scaleformHeap, "bScaleformHeap", Text("Crash when menus use much memory"), Text("Stops a crash when the menus and HUD of many mods need more than 128 MB. Only Fallout 4 1.10.163 has it."));
    Toggle(fixes.jointAngleWrap, "bJointAngleWrap", Text("Physics freeze on a broken joint"), Text("Stops a freeze when the physics of a ragdoll or a jointed object breaks down. Only Fallout 4 1.11 has it."));
    ContactSearch(fixes.contactSearch);
    Toggle(fixes.closestLocAlias, "bClosestLocAlias", Text("Quest locations \"closest to\" nowhere"), Text("Test feature. Stops a crash when a mod quest such as Sim Settlements 2 starts where you have no location."));
    Section(Text("Loading"));
    Toggle(fixes.materialRelease, "bMaterialRelease", Text("Crash while models load"), Text("Stops a rare crash when the game loads many models at once. Leave it on."));
    Toggle(fixes.textureUploadWait, "bTextureUploadWait", Text("Crash while textures get sharper"), Text("Stops a rare crash when the game loads a sharper version of a texture. Leave it on."));
    Toggle(fixes.textureRequests, "bTextureRequests", Text("Endless loading with many textures"), Text("Stops a rare loading screen that never ends in places with very many textures. Leave it on."));
    Toggle(fixes.visibilityChanges, "bVisibilityChanges", Text("Freeze when memory runs short"), Text("Stops a rare freeze while you walk around with very many mods. Leave it on."));
    Toggle(fixes.faceShapeRace, "bFaceShapeRace", Text("Crash while a save loads"), Text("Stops a rare crash while a save or a new area loads. Leave it on."));
    Toggle(fixes.grassShapeRace, "bGrassShapeRace", Text("Grass shape race on fast grid shifts"), Text("Stops a crash when you move fast or fast travel. Leave it on."));
    Section(Text("Starting the game"));
    Toggle(fixes.startOrder, "bStartOrder", Text("Crash at the start with many faces"), Text("Stops a crash while the game starts when several big conversions are active together. Characters wait until all hair and face parts are ready. Leave it on."));
    Toggle(fixes.archiveFolders, "bArchiveFolders", Text("Crash from folders marked for backup"), Text("Stops a crash at the start when a folder in Data has the Windows attribute \"archive\", which backup tools and some mod managers set. Leave it on."));
    Toggle(fixes.missingMasters, "bMissingMasters", Text("Mods that need a missing plugin"), Text("Leaves out only the plugin that cannot load and names it in the main menu. Without this the game closes while it starts. Leave it on."));
    Toggle(fixes.namelessActorValues, "bNamelessActorValues", Text("Actor values without a name"), Text("Stops a crash at the start when a plugin has an actor value without a name and another mod looks actor values up by name. Leave it on."));
    Toggle(fixes.scaleformFirstInit, "bScaleformFirstInit", Text("Scaleform first-frame render target"), Text("Stops a crash when the game starts. Leave it on."));
    Toggle(fixes.menuWaitsForRenderer, "bMenuWaitsForRenderer", Text("Main menu waits for the renderer"), Text("Stops a crash on the main menu when the intro is skipped. Leave it on."));
    Toggle(fixes.silentExits, "bSilentExits", Text("Name what closes the game"), Text("When the game closes without a crash log because of an error in a mod's DLL, FusionFramework.log names the DLL. The game still closes. Leave it on."));
    Toggle(fixes.percentInPluginName, "bPercentInPluginName", Text("Plugin names with a percent sign"), Text("Stops a possible crash at the start when a plugin has a name like \"100% Stealth.esp\"."));
    Toggle(fixes.mixedTints, "bMixedTints", Text("Crash from mixed face paint"), Text("Test feature. Stops a crash while the game starts when one mod changes the face paint of a race and another mod's character uses the old one."));
    Toggle(fixes.recordCheck, "bRecordCheck", Text("Check mods for broken items"), Text("Test feature. When the game starts, repairs weapon and armor mods with values that would crash it later. The log file names each one and its plugin."));
}

void Performance([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("While you play"));
    Toggle(toml.GetBool("Fixes", "bSunShadowCasters", false), "bSunShadowCasters", Text("Faster sun shadows in cities"),
           Text("Test feature. Outdoors, the game no longer draws sun shadows that you cannot see. With Fusion Shaders, Faster Shadows or Draw Calls Reducer it only keeps the shadows behind removed walls."),
           "Fixes", false);
    Toggle(fixes.padSearch, "bPadSearch", Text("Less searching for a controller"), Text("Without a controller the game looks for one every frame. This makes it look once a second, so each frame is a little shorter. A controller you plug in works within a second."), "Fixes", false);
    Toggle(fixes.idleQuests, "bIdleQuests", Text("Less work for idle quests"), Text("Test feature. Quests without a scene cost no time in each frame."), "Fixes", false);
    Toggle(fixes.jobThreadPriority, "bJobThreadPriority", Text("Fewer hitches on a busy processor"), Text("Test feature. The thread that hands out the work of each frame no longer waits behind other programs. With Addictol this is so already."), "Fixes", false);
    Toggle(fixes.scaleformFastStrings, "bScaleformFastStrings", Text("Fast Scaleform strings"), Text("Makes menus a little faster."));
    Toggle(fixes.quickPipboySort, "bQuickPipboySort", Text("Faster Pip-Boy pages"), Text("Test feature. The Pip-Boy changes its inventory pages without a hitch when you carry very many things."), "Fixes", false);
    PhysicsThreads(fixes.havokWorkers);
    Section(Text("Starting the game"));
    Toggle(fixes.ownThreadHooks, "bOwnThreadHooks", Text("Faster start of Fusion mods"), Text("The game starts a little faster, most of all when many programs are open."));
    Toggle(fixes.interfaceArchiveOnDisk, "bInterfaceArchiveOnDisk", Text("Keep the interface archive out of memory"), Text("Saves 489 MB of memory and starts the game faster from a slow disk."));
    Toggle(fixes.pluginLists, "bPluginLists", Text("Faster start with many mods"), Text("The game no longer goes through a list of all plugin combinations for each record it reads. Helps most with several hundred plugins."));
    Toggle(fixes.recordParts, "bRecordParts", Text("Faster reading of records"), Text("The game looks up once what a kind of record is made of, not again for each record. Shortens the start and helps a little when places load."));
    Toggle(fixes.smallPluginCache, "bSmallPluginCache", Text("Less memory for plugin files"), Text("Test feature. Saves 184 MB of memory while you play."));
    Section(Text("Loading"));
    Toggle(fixes.loadingWait, "bLoadingWait", Text("Sleep while loading"), Text("While a place or a saved game loads, the game asks again and again whether it is done and keeps a whole processor core busy. This makes it sleep until it is."), "Fixes", false);
    Toggle(fixes.cellSearch, "bCellSearch", Text("Places load faster with many mods"), Text("The game remembers where each plugin keeps its outdoor places instead of reading the plugin from the start for each one."), "Fixes", false);
    Toggle(fixes.knownQuestPlaces, "bKnownQuestPlaces", Text("Find quests at once"), Text("Test feature. Loading a save is faster, most of all with many plugins. The game remembers where each quest is instead of reading through the plugins again."));
    Toggle(fixes.questLinesOnce, "bQuestLinesOnce", Text("Faster loading with many quests"), Text("Test feature. The game collects the dialogue of all running quests faster. Works from the next load on."), "Fixes", false);
    Toggle(fixes.quickLoadCleanup, "bQuickLoadCleanup", Text("Faster last step of loading"), Text("Test feature. The game looks only at objects made while playing, not at every object of every mod. Works from the next load on."), "Fixes", false);
}

void Gameplay([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("World and actors"));
    Toggle(fixes.autoCalcHealth, "bAutoCalcHealth", Text("Auto-calculated health above 32767"), Text("Very tough enemies keep their full health instead of glitching."));
    Toggle(fixes.collisionMarkerOverlap, "bCollisionMarkerOverlap", Text("Actors placed inside collision markers stay put"), Text("Turrets and bosses stay where they belong instead of being pushed away."));
    Toggle(fixes.interiorCoordinateLimit, "bInteriorCoordinateLimit", Text("Large interior coordinates"), Text("In very big indoor areas, things stay where they belong instead of piling up at the door."));
    Toggle(fixes.patrolStartAtNearest, "bPatrolStartAtNearest", Text("Patrol \"Start At Nearest\""), Text("Guards on patrol start walking from the nearest spot."));
    Toggle(fixes.enableParentRace, "bEnableParentRace", Text("Objects that appear with another object"), Text("Two parts of the start no longer change the same list at once, which could leave an object hidden or shown by mistake until you restart."));
    Toggle(fixes.clothOffScreen, "bClothOffScreen", Text("NPC cloth keeps moving out of view"), Text("Capes and clothes keep moving when you look away, so they don't jump when you look back."));
    Toggle(fixes.ripePlants, "bRipePlants", Text("Ripe plants stay ripe in saves"), Text("Test feature. Crops and wild plants that have grown back no longer look picked after you load a save."));
    Toggle(fixes.wornEffects, "bWornEffects", Text("Companions keep the effects of their clothes"), Text("Test feature. Companions and settlers you dressed get the effects of worn gear back, such as legendary armor, after they were far away or you traded with them."));
    Toggle(fixes.longEffects, "bLongEffects", Text("Effects in long games"), Text("Test feature. Perks and armor bonuses that depend on something still switch on and off after 36 hours of play. Does nothing with Addictol's own fix or MGEFConditionFix."), "Fixes", false);
    Section(Text("Quests and dialogue"));
    Toggle(fixes.dialogueConditionScope, "bDialogueConditionScope", Text("Dialogue alias conditions under XDI"), Text("Fixes missing dialogue options in some mods."));
    Toggle(fixes.storyConditionScope, "bStoryConditionScope", Text("Story Manager alias conditions"), Text("Fixes some mod quests that never start."));
    Toggle(fixes.lineResets, "bLineResets", Text("Speech challenges come back on time"), Text("Test feature. Repeatable speech challenges and other lines come back after their hours. In the game some come an hour late, and those used after 23:00 never."), "Fixes", false);
    Toggle(fixes.papyrusNoWait, "bPapyrusNoWait", Text("Scripts wait less"), Text("Test feature. Scripts that only ask the game something get the answer at once instead of a frame later, so quests, doors and mods that ask a lot react faster."), "Fixes", false);
    Section(Text("Controls, sound and text"));
    Toggle(fixes.inputDeviceSwitch, "bInputDeviceSwitch", Text("Keyboard and controller together"), Text("Use your keyboard, mouse or controller at any time. Without it, turning on a controller switches off the keyboard and mouse. Does nothing with Addictol or WattzIO, which have their own."));
    Toggle(fixes.keyTaps, "bKeyTaps", Text("Short key taps are not lost"), Text("A key or mouse button you tap while the game hangs for a moment still counts."), "Fixes", false);
    Toggle(fixes.soundDelay, "bSoundDelay", Text("Sounds start sooner"), Text("Gunshots, steps and other sounds follow the picture faster."), "Fixes", false);
    Toggle(fixes.musicContinuity, "bMusicContinuity", Text("Music keeps playing across cells with the same music"), Text("Music keeps playing between areas instead of starting over."));
    Toggle(fixes.englishText, "bEnglishText", Text("Broken characters in English text"), Text("Curly quotes, dashes and accented letters show properly in the game and in English mods such as Fallout: London."));
    Toggle(fixes.videosFillScreen, "bVideosFillScreen", Text("Videos fill the screen"), Text("The intro and the main menu's video fill a screen that is wider than 16:9 instead of showing black bars. The top and bottom are cut off, with any subtitles there."));
}

void Scenery([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("Land and looks"));
    Toggle(fixes.stuckLod, "bStuckLOD", Text("Distant objects stuck over loaded land"), Text("The rough distant version of a place goes away once the real one has loaded."));
    SameFix({ L"StuckLODFix.dll", L"StuckLODFixRD.dll" }, "Stuck LOD Fix");
    Toggle(fixes.overloadedLand, "bOverloadedLand", Text("Black ground"), Text("Ground that a mod painted with too many textures no longer turns black."));
    SameFix({ L"BlackLandscapeFixRD.dll" }, "Black Landscape Fix");
    Toggle(fixes.flightDetail, "bFlightDetail", Text("Sharper land from the air"), Text("Far land shows more detail while you fly. Near the ground your own setting applies again."));
    Toggle(fixes.seeThroughShine, "bSeeThroughShine", Text("Right shine on see-through things"), Text("Test feature. Matt items in the Pip-Boy, dull glass and things that fade in or out no longer shine as if polished."), "Fixes", false);
    Toggle(fixes.layerOrder, "bLayerOrder", Text("Right order of see-through layers"), Text("Test feature. Glass and effects of one object that lie almost in the same place are drawn from back to front."), "Fixes", false);
    Toggle(toml.GetBool("Fixes", "bBeamsAlwaysDrawn", false), "bBeamsAlwaysDrawn", Text("No missing laser beams and tracers"),
           Text("Test feature. When many shots start at the same moment, every one is drawn."), "Fixes", false);
    Toggle(fixes.moreReflections, "bMoreReflections", Text("Room for more reflections"),
           Text("Test feature. Metal, glass and eyes keep their own reflection when many different ones are in use. Takes 45 MB of video memory."));
    Section(Text("Visibility"));
    Toggle(toml.GetBool("Fixes", "bFinerVisibility", false), "bFinerVisibility", Text("Hide more behind walls"),
           Text("Test feature. In towns outside downtown and indoors, the game draws fewer things you cannot see."), "Fixes", false);
    TinyObjects(toml);
    Toggle(toml.GetBool("Fixes", "bSkipFadedLamps", false), "bSkipFadedLamps", Text("Skip lamps that have faded out"),
           Text("Test feature. Lamps too far away to give light are no longer drawn."), "Fixes", false);
    Toggle(toml.GetBool("Fixes", "bWorldStaysVisible", false), "bWorldStaysVisible", Text("World stays visible inside walls"),
           Text("Test feature. The world no longer disappears while the free camera is in a wall or under the ground."), "Fixes", false);
    Toggle(toml.GetBool("Fixes", "bFewerCellStops", false), "bFewerCellStops", Text("Fewer loading stops outdoors"),
           Text("Test feature. The game no longer stops to wait for a place's visibility data, or for files a mod does not have."), "Fixes", false);
    Section(Text("Precombines"));
    Toggle(fixes.precombineOverflowIndex, "bOverflowIndex", Text("Large precombine mods"), Text("Test feature. Stops a crash at startup with some very big mods."), "Precombines");
    Toggle(toml.GetBool("Precombines", "bKeepPrevis", false), "bKeepPrevis", Text("Keep previs after harmless edits"),
           Text("Test feature. A place stays fast when a mod only saved its objects or ground again without a visible change. Works as a place loads; for .esp mods, restart the game."),
           "Precombines", false);
    Toggle(toml.GetBool("Precombines", "bKeepPrevisWithScripts", false), "bKeepPrevisWithScripts", Text("Also when a mod added a script"),
           Text("Test feature. Mods whose scripts hide or change such objects, like street lamps that switch off, may not work."), "Precombines", false);
    if (toml.GetBool("Precombines", "bKeepPrevis", false)) {
        Toggle(toml.GetBool("Precombines", "bKeepPrevisChangedObjects", false), "bKeepPrevisChangedObjects", Text("Also when a mod changed some objects"),
               Text("Test feature. Objects a mod moved, removed, replaced or gave a script are taken out of the merged scenery one by one. The rest of the place stays fast."), "Precombines", false);
        Toggle(toml.GetBool("Precombines", "bKeepPrevisNewGround", false), "bKeepPrevisNewGround", Text("Also when a mod reshaped the ground"),
               Text("Test feature. The place keeps its merged scenery. Where the ground was only raised, it keeps its previs too."), "Precombines", false);
        Toggle(toml.GetBool("Precombines", "bKeepPrevisCellRecords", false), "bKeepPrevisCellRecords", Text("Also when a mod left the previs data out"),
               Text("Test feature. For mods that edit a place and were saved without its previs data. A few authors do that on purpose."), "Precombines", false);
    }
    Toggle(toml.GetBool("Precombines", "bPeopleBehindOpenings", false), "bPeopleBehindOpenings", Text("People behind removed walls"),
           Text("Test feature. People, animals and other moving things show up behind a wall that was scrapped or removed."), "Precombines", false);
    Toggle(toml.GetBool("Precombines", "bRestorePrevisDates", false), "bRestorePrevisDates", Text("Previs that an add-on switched off"),
           Text("Test feature. 14 places, such as the General Atomics Factory, get back the previs that the official add-ons take away by mistake. Works as a place loads."), "Precombines", false);
    Toggle(toml.GetBool("Precombines", "bMatchPrevisObjects", false), "bMatchPrevisObjects", Text("Previs for single objects of add-ons"),
           Text("Test feature. Single objects of add-ons and converted worlds use the previs of their place. Works as a place loads."), "Precombines", false);
    Toggle(toml.GetBool("Precombines", "bLightPluginScenery", false), "bLightPluginScenery", Text("Merged scenery of light plugins"),
           Text("Test feature. Places that a light plugin (ESL) added find their merged scenery and previs files. Works as a place loads."), "Precombines", false);
    Toggle(toml.GetBool("Precombines", "bLargeInteriors", false), "bLargeInteriors", Text("Very large interiors"),
           Text("Test feature. Interiors with more than 16,384 pieces of merged scenery, as in some converted games, show all of them. Works as you enter."), "Precombines", false);
}

void Limits([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("Saved games"));
    Toggle(fixes.saveWriteCheck, "bSaveWriteCheck", Text("Check each save"), Text("If a save cannot be written, for example because the disk is full, it is removed, your older save stays and a message tells you. Saving takes a little longer."));
    Toggle(fixes.cutOffSaves, "bCutOffSaves", Text("Refuse broken saves"), Text("A save file whose end is missing gets a message instead of freezing the game."));
    Section(Text("Plugins"));
    Toggle(fixes.pluginLimit, "bPluginLimit", Text("Warn about too many plugins"), Text("Shows a message in the main menu when more than 254 full plugins are active. The game accepts them, but your saves break."));
    Toggle(fixes.longArchiveLists, "bLongArchiveLists", Text("Long archive lists"), Text("Loads all archives of a long list in Fallout4Custom.ini. The game alone stops after 1,023 characters, so the last mods in it are missing. Leave it on."));
    HandleWatch(fixes);
}

void Advanced([[maybe_unused]] const fusionfixes::Settings& fixes, [[maybe_unused]] const Document& toml)
{
    Section(Text("File streamer"));
    Toggle(fixes.streamerColdListFix, "bStreamerColdListFix", Text("Cold list fix"), Text("Stops a rare crash while the game loads."));
    Toggle(fixes.streamerAtomicSignal, "bStreamerAtomicSignal", Text("Atomic read counters"), Text("Stops the game from sometimes freezing while it loads."));
    Toggle(fixes.streamerTombstoneRebuild, "bStreamerTombstoneRebuild", Text("Rebuild page-cache table"), Text("Keeps loading fast in long play sessions."));
    Toggle(fixes.bsFilePrefetchLifetime, "bBSFilePrefetchLifetime", Text("Prefetch lifetime fix"), Text("Stops a rare crash while the game loads."));
    Section(Text("World streaming"));
    Toggle(fixes.directionalLoadingPriority, "devDirectionalLoadingPriority", Text("Directional loading priority"), Text("Give scenery ahead of you higher priority when you move quickly outdoors."));
    Toggle(fixes.predictiveCellLoading, "devPredictiveCellLoading", Text("Predictive cell loading"), Text("Read data for upcoming areas early, based on your speed and direction."));
    Toggle(fixes.resourceWorkerWake, "devResourceWorkerWake", Text("Wake graphics worker"), Text("Let scenery finish loading sooner by waking the graphics worker as soon as a frame is presented."));
    Toggle(fixes.deferGeometryRetries, "devDeferGeometryRetries", Text("Defer scenery retries"), Text("Let other objects load while scenery waits for graphics buffers."));
    Toggle(fixes.adaptiveReferenceBudget, "devAdaptiveReferenceBudget", Text("Adaptive reference budget"), Text("Use spare time at 60 FPS to finish loading nearby objects."));
    Toggle(fixes.predictiveGeometryLoading, "devPredictiveGeometryLoading", Text("Predictive scenery loading"), Text("Request combined scenery and visibility data ahead of the moving grid."));
    Toggle(fixes.resourceBatch, "devResourceBatch", Text("Batch graphics requests"), Text("Group notifications when several graphics requests arrive together."));
    Toggle(fixes.shapeBatch, "devShapeBatch", Text("Batch scenery shapes"), Text("Ask for the graphics buffers of all shapes of a model before waiting for them."));
    Toggle(fixes.flightObjects, "devFlightObjects", Text("Sharper buildings from the air"), Text("Test feature. Far buildings keep their better versions farther away while you fly. Costs frame rate and memory. Needs the switch above."));
    Section(Text("Diagnostics"));
    Toggle(fixes.freezeReports, "bFreezeReports", Text("Write a report when the game freezes"),
           Text("When the game stops for more than 10 seconds, a text file next to the F4SE logs says what every part of the game was doing. Add it to a bug report."));
    Toggle(fixes.startTimes, "devStartTimes", Text("Measure the start"), Text("For testing only. Writes to the log how long the parts of the start take and how often the game checks what kind of thing an object is."));
    Toggle(fixes.furnitureTiming, "devFurnitureTiming", Text("Time furniture searches"), Text("For testing only. Writes to the log how long people search for something to sit on or work at."));
    Toggle(toml.GetBool("Precombines", "bDevObjectTables", false), "bDevObjectTables",
           Text("Precombine object tables"), Text("Test rotation matching and GPU restoration for hidden objects. Requires restart."), "Precombines");
    Toggle(toml.GetBool("Fixes", "devMemoryLog", false), "devMemoryLog",
           Text("Write memory use to the log"), Text("For testing only. FusionFramework.log gets a line every ten seconds."), "Fixes", false);
    Toggle(toml.GetBool("Fixes", "devDrawReport", false), "devDrawReport", Text("Draw report"),
           Text("Every 10 seconds, one line in FusionFramework.log about what the game draws and waits for."), "Fixes", false);
    Toggle(toml.GetBool("AnimationBridge", "bTailRestPoseOnly", false), "bTailRestPoseOnly",
           Text("Converted tails hold their rest pose"), Text("For testing only. Leave it off."), "AnimationBridge", false);
}

struct FixesTab
{
    const char* id;  // the leading @ leaves the scrolling to a found setting to the host
    const char* title;
    void (*draw)(const fusionfixes::Settings&, const Document&);
};
constexpr FixesTab kTabs[]{
    { "@crashes", "Crash fixes", Crashes },
    { "@performance", "Performance and loading", Performance },
    { "@gameplay", "Gameplay fixes", Gameplay },
    { "@scenery", "Scenery and previs", Scenery },
    { "@limits", "Limits and saves", Limits },
    { "@advanced", "Advanced", Advanced },
};

class Page final : public fusionui::Client
{
public:
    void DrawSettingsNavigation(const fusionui::FrameContext&) override
    {
        Index();
        for (const auto& tab : kTabs) {
            ImGui::PushID(tab.id);
            if (w::NavigationItem("##page", Text(tab.title).c_str(), nullptr, current_ == &tab)) Show(tab);
            ImGui::PopID();
        }
    }

    void Draw(const fusionui::FrameContext&) override
    {
        Index();
        if (const auto jump = fusionui::TakeSettingsJump(*this))
            for (const auto& tab : kTabs)
                if (jump->page == tab.id) Show(tab);
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkFixes", { -theme::Px(24), -theme::Px(16) });
        if (std::exchange(toTop_, false)) ImGui::SetScrollY(0);
        w::Title(Text(current_->title));
        const auto shared = FrameworkToml().LoadShared();
        w::Muted(Text("Switches marked Restart take effect on the next game launch."));
        current_->draw(fusionfixes::ReadSettings(*shared), *shared);
        ImGui::EndChild();
    }

private:
    void Show(const FixesTab& tab)
    {
        toTop_ = current_ != &tab;
        current_ = &tab;
    }

    // Every page, not only the open one, so the search finds them all. Again after a change of language.
    void Index()
    {
        const auto* language = fusionui::localization::Installed();
        const auto now = language ? language->chosen() : std::string{};
        if (indexed_ == now) return;
        indexed_ = now;
        const auto shared = FrameworkToml().LoadShared();
        const auto fixes = fusionfixes::ReadSettings(*shared);
        std::vector<fusionui::SettingsEntry> entries;
        listing = &entries;
        for (const auto& tab : kTabs) {
            const auto first = entries.size();
            tab.draw(fixes, *shared);
            for (auto& entry : std::span(entries).subspan(first)) entry.page = tab.id;
        }
        listing = nullptr;
        fusionui::SetSettingsIndex(*this, entries);
    }

    const FixesTab* current_ = &kTabs[0];
    bool toTop_ = false;
    std::optional<std::string> indexed_;
};
Page page;

void LoadScreenGames(const Document& toml)
{
    ImGui::Indent(theme::Px(24));
    for (const auto& game : loadscreens::kGames) {
        if (std::ranges::none_of(game.plugins, [](auto plugin) { return forms::LoadedFile(plugin) != nullptr; })) continue;
        Toggle(toml.GetBool("LoadScreens", game.key, true), game.key, std::vformat(Text("Loading screens: {}"), std::make_format_args(game.name)),
               Text("Off: this game's loading screens and tips never show, in any world. With every game off, loading screens are black."), "LoadScreens");
    }
    ImGui::Unindent(theme::Px(24));
}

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
        LoadScreenGames(toml);
        Toggle(toml.GetBool("Clouds", "bEnabled", true), "bEnabled", Text("Converted worlds' own clouds"), Text("Places from other games draw their clouds the way their own game does."), "Clouds");
        LightLODSettings(toml);
        Toggle(toml.GetBool("ModelSwaps", "bEnabled", true), "bEnabled", Text("Skin mods swap weapon and armor meshes"), Text("Weapon and armor skins from mods change how your gear looks."), "ModelSwaps");
        Toggle(toml.GetBool("DenseLand", "bEnabled", true), "bEnabled", Text("Dense land"), Text("Worlds that come with a terrain file get smoother, more detailed ground. Fusion Shaders draws it when installed."), "DenseLand");
        Toggle(toml.GetBool("Controls", "bSwapMouseButtons", false), "bSwapMouseButtons", Text("Swap mouse buttons"),
               Text("Off: the left mouse button uses the left hand and the right button the right hand. On: the game's own order, the right hand on the left button. For hand spells and for Dual Wield's weapons. Controller triggers never change."),
               "Controls", false);
        if (Toggle(toml.GetBool("WorldLimits", "bDisableHeightLimits", false), "bDisableHeightLimits", Text("Disable Height Limits"),
                   Text("Outdoors, you, vehicles and loose objects can stay high above the land instead of being sent back to the ground."),
                   "WorldLimits", false))
            worldlimits::Refresh();
        if (Toggle(toml.GetBool("WorldLimits", "bDisableBorders", false), "bDisableBorders", Text("Disable Borders"),
                   Text("Walk, drive and fly past the edge of a world instead of being turned back. Past the edge the land may be empty or missing."),
                   "WorldLimits", false))
            worldlimits::Refresh();
        TalkDistance(toml);
        w::Heading(Text("Elder Scrolls"));
        Toggle(toml.GetBool("Bows", "bEnabled", true), "bEnabled", Text("Bows and crossbows"), Text("Bows and crossbows from Elder Scrolls mods work properly."), "Bows");
        Toggle(toml.GetBool("Bows", "bStagger", true), "bStagger", Text("Skyrim bow stagger"), Text("Arrows can knock enemies off balance, like in Skyrim."), "Bows");
        Toggle(toml.GetBool("HandCasting", "bEnabled", true), "bEnabled", Text("Hand casting"), Text("Cast spells from your hands, like in Elder Scrolls games."), "HandCasting");
        if (Toggle(toml.GetBool("Origins", "bRacialAbilities", false), "bRacialAbilities", Text("Racial abilities"), Text("Your character's race gives its own abilities, like a Nord's resistance to frost."), "Origins", false))
            fusionui::QueueGameTask([] { origins::Refresh(); });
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
        const auto selected = alternatestart::Chosen();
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
        if (const auto plugin = alternatestart::SwitchedOff(alternatestart::Chosen()); !plugin.empty())
            w::Muted(fusionui::localization::Format("This start can't run: {} is not active. Turn it on in the plugin list of your mod manager.", plugin));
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
        w::Heading(Text("Cursor size"));
        static float cursorPercent = 0;
        static bool cursorEditing = false;
        if (!cursorEditing) cursorPercent = fusionui::common::CursorScale() * 100.0F;
        ImGui::SetNextItemWidth(-1);
        if (w::SliderFloat("##cursorSize", cursorPercent, fusionui::common::kMinCursorScale * 100.0F, fusionui::common::kMaxCursorScale * 100.0F, "%.0f%%"))
            fusionui::common::SetCursorScale(cursorPercent / 100.0F, false);
        cursorEditing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) fusionui::common::SetCursorScale(cursorPercent / 100.0F);
        w::Tooltip(Text("Size of the mouse and controller cursor in every Fusion menu: the HUD, the map, the tools and these settings. Menus Fallout 4 draws itself keep the game's cursor.").c_str());
        fusionui::common::FontPicker();
        SettingsWindowTheme();
        ImGui::EndChild();
    }

private:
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
    weather::RegisterPage();
    backupspage::RegisterPage();
}
}
