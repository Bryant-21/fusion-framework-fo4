#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "../fusionpapyrus/Providers.h"
#include "Stash.h"

#include "../LegacyMods.h"
#include "CatalogRules.h"
#include "Settings.h"
#include "Text.h"
#include "fusionframework/Api.h"
#include "fusionframework/ContainerNetworks.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/PluginCatalog.h"
#include "fusionframework/contracts/B21Stash.h"

#include <RE/B/BGSKeyword.h>
#include <RE/T/TESObjectCONT.h>
#include <RE/T/TESObjectREFR.h>

#include <array>
#include <atomic>
#include <optional>
#include <string_view>

namespace fusionframework::stash {

namespace {
namespace networks = fusionframework::networks;

// Default home of the stash: B21_FF_Stash_ref_Home. A catalog "homes" entry replaces it.
constexpr std::uint32_t    kDefaultHomeID = 0x000801;
constexpr std::string_view kPlugin        = "FusionFramework.esl";

// Framework ids of stash, scrap and ammo (catalog::kNetworks order); nullopt while a network is off.
std::array<std::optional<std::uint32_t>, catalog::kNetworks.size()> ids;

std::atomic_bool storageRequested{ false };

// Junk is what a workshop would scrap: a MiscObject with at least one component.
bool is_junk_item(const RE::TESForm* form)
{
    // componentData is a pointer and is null for a MiscObject that scraps into
    // nothing, so the null check is the "not junk" case rather than a guard.
    const auto* misc = form ? form->As<RE::TESObjectMISC>() : nullptr;
    return misc && misc->componentData && !misc->componentData->empty();
}

// Zero while the limit is off. Read per deposit so a settings change applies at once.
double stash_weight_limit()
{
    const auto values = settings::Load();
    return values.weightLimit ? static_cast<double>(values.limitPounds) : 0.0;
}

// Resolves one catalog container; null (and a warning) when it is missing or of another type.
const RE::TESObjectCONT* resolve_container(const catalog::Key& key)
{
    auto* form = fusionframework::forms::LookupForm(key.second, key.first);
    auto* cont = form ? form->As<RE::TESObjectCONT>() : nullptr;
    if (!cont) {
        spdlog::warn("stash catalog: {}:{:06X} is not a loaded container or keyword", key.first, key.second);
    }
    return cont;
}

catalog::Entries read_catalogs()
{
    catalog::Entries entries;
    for (const auto& document : fusionframework::catalog::LoadDocuments("FusionFramework", "Stash")) {
        if (!catalog::Merge(entries, document.json)) {
            spdlog::error("stash catalog: {} skipped (not a version 1 catalog)", document.plugin);
        }
    }
    return entries;
}

void apply_catalogs(const catalog::Entries& entries, std::array<networks::Network, catalog::kNetworks.size()>& pools)
{
    for (const auto& [key, entry] : entries.members) {
        const auto network = catalog::NetworkIndex(entry);
        const auto join    = catalog::JoinOf(entry);
        if (!network || !join) {
            spdlog::warn("stash catalog: member {}:{:06X} has no valid network or join", key.first, key.second);
            continue;
        }
        auto& pool = pools[*network];
        auto* form = fusionframework::forms::LookupForm(key.second, key.first);
        if (auto* keyword = form ? form->As<RE::BGSKeyword>() : nullptr) {
            pool.keywords.push_back(keyword);
            continue;
        }
        auto* cont = resolve_container(key);
        if (!cont) {
            continue;
        }
        auto& list = *join == catalog::Join::kBuilt    ? pool.built :
                     *join == catalog::Join::kAnywhere ? pool.anywhere :
                                                         pool.workshops;
        list.push_back(cont);
    }
    for (std::size_t i = 0; i < pools.size(); ++i) {
        const auto home = entries.homes.find(std::string(catalog::kNetworks[i]));
        const auto key  = home != entries.homes.end() ? catalog::Form(home->second) : std::nullopt;
        if (key) {
            pools[i].home = fusionframework::forms::LookupFormID(key->id, key->plugin);
            if (!pools[i].home) {
                spdlog::error("stash catalog: {} home {}:{:06X} not found", pools[i].name, key->plugin, key->id);
            }
        } else if (i == 0) {
            pools[i].home = fusionframework::forms::LookupFormID(kDefaultHomeID, kPlugin);
        }
    }
}

bool add_networks(const catalog::Entries& entries)
{
    std::array<networks::Network, catalog::kNetworks.size()> pools{};
    pools[0] = { .name = "stash",
                 .fullMessage = [] { return i18n::Text("Your stash is full."); },
                 .weightLimit = &stash_weight_limit,
                 .workbenchSource = true };
    pools[1] = { .name = "scrap",
                 .accepts = &is_junk_item,
                 .rejectMessage = [] { return i18n::Text("Only junk can be stored in the Scrapbox."); } };
    pools[2] = { .name = "ammo",
                 .accepts = [](const RE::TESForm* form) { return form->Is(RE::ENUM_FORM_ID::kAMMO); },
                 .rejectMessage = [] { return i18n::Text("Only ammo can be stored in the Ammo Box."); } };
    apply_catalogs(entries, pools);

    // A network with no home has nowhere to keep its inventory, so it is dropped
    // rather than run headless. Losing the stash's home is fatal; scrap and ammo
    // have a home only when a catalog names one.
    if (!pools[0].home) {
        spdlog::error("stash: no home reference; is {} active?", kPlugin);
        return false;
    }
    for (std::size_t i = 0; i < pools.size(); ++i) {
        if (!pools[i].home) {
            spdlog::info("stash[{}]: no catalog names a home; network off", pools[i].name);
            continue;
        }
        ids[i] = networks::Add(pools[i]);
        if (!ids[i] && i == 0) {
            return false;
        }
    }

    spdlog::info("stash: installed (stash {:08X}, scrap {:08X}, ammo {:08X})",
                 pools[0].home, pools[1].home, pools[2].home);
    return true;
}

const FusionPapyrus_Stash fusionPapyrusTable{ sizeof(FusionPapyrus_Stash), StashHome };
} // namespace

void OnPostLoad()
{
    if (legacy::DllLoaded(legacy::Mod::kStash)) return;
    static constexpr B21Stash_Api api{ sizeof(B21Stash_Api), &StashHome,
                                       [](RE::TESObjectREFR* ref) { return IsStashMember(ref); }, &SyncCamp,
                                       &StashFull };
    fusionframework::api::Publish(kB21StashApi, &api);
    if (!fusionpapyrus::providers::Provide(fusionpapyrus::providers::kStash, &fusionPapyrusTable))
        spdlog::info("FusionPapyrus not loaded; Fusion:FO76 abIncludeStash stays neutral");
}

void Install()
{
    if (legacy::DllLoaded(legacy::Mod::kStash)) {
        spdlog::warn("stash: B21_Stash.dll is loaded and runs the shared stash; Fusion Framework's stays off");
        return;
    }
    const auto entries = read_catalogs();
    storageRequested = entries.turnOnStorage;
    settings::RegisterPage(!fusionframework::forms::LoadedFile(kPlugin));
    if (!settings::Load().enabled) {
        spdlog::info("stash: off ([Stash] sSharedStash)");
        return;
    }
    if (!add_networks(entries)) spdlog::error("shared stash unavailable");
}

bool StorageRequested()
{
    return storageRequested;
}

RE::TESObjectREFR* StashHome()
{
    return ids[0] ? networks::Home(*ids[0]) : nullptr;
}

bool IsStashMember(const RE::TESObjectREFR* ref)
{
    return ids[0] && networks::NetworkOf(ref) == ids[0];
}

bool StashFull()
{
    return ids[0] && networks::Full(*ids[0]);
}

void SyncCamp(RE::TESObjectREFR* workshop, RE::TESObjectREFR* scrap, RE::TESObjectREFR* ammoStore)
{
    const std::array refs{ workshop, scrap, ammoStore };
    for (std::size_t i = 0; i < refs.size(); ++i) {
        if (refs[i] && ids[i]) {
            networks::Sync(*ids[i], refs[i]);
        }
    }
}

} // namespace fusionframework::stash
