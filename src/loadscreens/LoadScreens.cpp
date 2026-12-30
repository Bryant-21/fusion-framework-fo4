#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PluginCatalog.h"
#include "../FrameworkToml.h"
#include "LoadScreens.h"
#include "LoadScreensRules.h"
#include "../GameIDs.h"

#include <format>
#include <unordered_map>
#include <unordered_set>

// FO4 picks a load screen from those whose conditions pass in LoadingMenu::PopulateLoadScreens; the hook sits on the
// per-screen condition test, so the engine still splits art from defaults, sorts, and picks at random.
// RE: docs/re/load-screens.md.
namespace fusionframework::loadscreens {
namespace {
using CanDisplayFn = bool (*)(RE::TESLoadScreen*);

CanDisplayFn original{};
// Parallel per catalog, in load order.
std::vector<std::string> plugins;
std::vector<const RE::TESFile*> files;
std::vector<std::vector<std::uint32_t>> worldLocations;
std::unordered_map<std::uint32_t, int> screenCatalog;
std::vector<const RE::TESFile*> hiddenFiles;
std::unordered_set<std::uint32_t> hiddenScreens;

// PopulateLoadScreens, CanDisplay's only caller, puts the load's destination location (LoadingMenu::loadLocation, set
// by whoever opened the menu) in the player's current location while it tests the screens.
int DestinationOfLoad(const RE::BGSLocation*& location)
{
    const auto* player = RE::PlayerCharacter::GetSingleton();
    location = player ? player->currentLocation : nullptr;
    std::vector<std::uint32_t> chain;
    // shortcut: a parent cycle in bad data stops at 64 levels instead of hanging the load.
    for (const auto* at = location; at && chain.size() < 64; at = at->parentLoc) chain.push_back(at->GetFormID());
    return Destination(worldLocations, chain, [](int i, std::uint32_t id) { return files[i]->IsFormInMod(id); });
}

void LogDestination(const RE::BGSLocation* location, int destination)
{
    static const RE::BGSLocation* last{};
    static bool logged{};
    if (logged && location == last) return;
    logged = true;
    last = location;
    spdlog::info("load screens: load into location [{:08X}] shows {}", location ? location->GetFormID() : 0u,
                 destination == kNoWorld ? std::string("Fallout 4's screens") : plugins[destination] + "'s screens");
}

bool CanDisplay(RE::TESLoadScreen* screen)
{
    if (hiddenScreens.contains(screen->GetFormID())) return false;
    if (files.empty()) return original(screen);
    const RE::BGSLocation* location{};
    const int destination = DestinationOfLoad(location);
    LogDestination(location, destination);
    const auto owner = screenCatalog.find(screen->GetFormID());
    return Eligible(destination, owner == screenCatalog.end() ? kNoWorld : owner->second) && original(screen);
}

void Load(const catalog::CatalogDocument& document)
{
    std::string error;
    const auto world = Parse(document.json, error);
    const auto* file = forms::LoadedFile(document.plugin);
    if (!world || !file) {
        spdlog::error("load screens: {}: {}", document.plugin, world ? "plugin is not loaded" : error);
        return;
    }
    // Its world is claimed by nobody then, so it shows Fallout 4's screens.
    if (std::ranges::find(hiddenFiles, file) != hiddenFiles.end()) return;
    std::vector<std::uint32_t> locations;
    for (const auto& key : world->worldspaces) {
        const auto* worldspace = forms::LookupForm<RE::TESWorldSpace>(key.id, key.plugin);
        if (worldspace && worldspace->location)
            locations.push_back(worldspace->location->GetFormID());
        else
            spdlog::warn("load screens: {}: worldspace {:06X}:{} is not loaded or has no location", document.plugin, key.id, key.plugin);
    }
    // A list that resolved to nothing must not widen to every location.
    if (!world->worldspaces.empty() && locations.empty()) return;
    std::vector<std::uint32_t> screens;
    if (world->screens) {
        for (const auto& key : *world->screens) {
            if (const auto* screen = forms::LookupForm<RE::TESLoadScreen>(key.id, key.plugin))
                screens.push_back(screen->GetFormID());
            else
                spdlog::warn("load screens: {}: screen {:06X}:{} is not loaded", document.plugin, key.id, key.plugin);
        }
    } else {
        for (const auto* screen : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESLoadScreen>())
            if (screen && file->IsFormInMod(screen->GetFormID())) screens.push_back(screen->GetFormID());
    }
    if (screens.empty()) {
        spdlog::warn("load screens: {}: no load screens; skipped", document.plugin);
        return;
    }
    const auto index = static_cast<int>(files.size());
    for (const auto id : screens) screenCatalog.insert_or_assign(id, index);
    spdlog::info("load screens: {} shows {} screen(s) in {}", document.plugin, screens.size(),
                 locations.empty() ? std::string("its own locations") : std::format("{} worldspace(s)", locations.size()));
    plugins.push_back(document.plugin);
    files.push_back(file);
    worldLocations.push_back(std::move(locations));
}

void HideSwitchedOff(const config::Document& toml)
{
    for (const auto& game : kGames) {
        if (toml.GetBool("LoadScreens", game.key, true)) continue;
        for (const auto plugin : game.plugins)
            if (const auto* file = forms::LoadedFile(plugin)) hiddenFiles.push_back(file);
    }
    if (hiddenFiles.empty()) return;
    for (const auto* screen : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESLoadScreen>())
        if (screen && std::ranges::any_of(hiddenFiles, [&](const auto* file) { return file->IsFormInMod(screen->GetFormID()); }))
            hiddenScreens.insert(screen->GetFormID());
    spdlog::info("load screens: {} screen(s) of switched off games hidden", hiddenScreens.size());
}
}

void Install()
{
    if (original) return;
    const auto toml = FrameworkToml().Load();
    HideSwitchedOff(toml);
    if (toml.GetBool("LoadScreens", "bEnabled", true))
        for (const auto& document : catalog::LoadDocuments("FusionFramework", "LoadScreens")) Load(document);
    if (files.empty() && hiddenScreens.empty()) return;
    if (!hooks::Install({ids::LoadScreens::CanDisplay, reinterpret_cast<void*>(CanDisplay), reinterpret_cast<void**>(&original)},
                        "load screens")) {
        plugins.clear();
        files.clear();
        worldLocations.clear();
        screenCatalog.clear();
        hiddenScreens.clear();
    }
}
}
