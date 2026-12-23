#pragma once

#include "fusionframework/PluginCatalogRules.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

// F4SE/Plugins/FusionFramework/Stash/<plugin>.json, merged in load order (plugin catalog contract):
//   { "version": 1,
//     "turnOnStorage": true,   (the stash and power armor storage are on unless the player turned them off)
//     "homes":   [ { "network": "stash", "form": "Plugin.esm:REFR" } ],
//     "members": [ { "form": "Plugin.esm:CONT or KYWD", "network": "stash", "join": "built" } ] }
// Pure logic: no RE types.
namespace fusionframework::stash::catalog {

using fusionframework::catalog::FormKey;

inline constexpr std::array<std::string_view, 3> kNetworks{ "stash", "scrap", "ammo" };

// built: a container the player built (or one carrying the keyword) joins.
// anywhere: every reference of the container joins, placed in the world or built.
// workshop: as anywhere, and stays registered while unloaded so production still reaches the network.
enum class Join { kBuilt, kAnywhere, kWorkshop };

using Key = std::pair<std::string, std::uint32_t>;

struct Entries {
    std::map<std::string, nlohmann::json> homes;  // keyed by network
    std::map<Key, nlohmann::json> members;        // keyed by form
    bool turnOnStorage{ false };
};

// [Stash] sSharedStash and [PowerArmor] sChassisStorage: on, off, else auto. `before` is the true/false key 3.0 had;
// its false was the shipped default, not a choice, so only true counts.
inline bool StorageOn(std::string_view mode, bool before, bool requested)
{
    return mode == "on" || (mode != "off" && (before || requested));
}

inline std::optional<std::size_t> NetworkIndex(const nlohmann::json& entry)
{
    const auto found = entry.find("network");
    if (found == entry.end() || !found->is_string()) return std::nullopt;
    for (std::size_t i = 0; i < kNetworks.size(); ++i)
        if (found->get<std::string>() == kNetworks[i]) return i;
    return std::nullopt;
}

inline std::optional<FormKey> Form(const nlohmann::json& entry)
{
    const auto found = entry.find("form");
    if (found == entry.end() || !found->is_string()) return std::nullopt;
    return fusionframework::catalog::ParseFormKey(found->get<std::string>());
}

inline std::optional<Join> JoinOf(const nlohmann::json& entry)
{
    const auto found = entry.find("join");
    if (found == entry.end()) return Join::kBuilt;
    if (!found->is_string()) return std::nullopt;
    const auto join = found->get<std::string>();
    if (join == "built") return Join::kBuilt;
    if (join == "anywhere") return Join::kAnywhere;
    if (join == "workshop") return Join::kWorkshop;
    return std::nullopt;
}

// False for a document this reader does not understand; it is then left out whole.
inline bool Merge(Entries& into, const nlohmann::json& document)
{
    if (!document.is_object()) return false;
    // value() would throw on a non-number version, out of the kGameDataReady handler.
    if (const auto version = document.find("version"); version == document.end() || !version->is_number_integer() || *version != 1) return false;
    if (const auto on = document.find("turnOnStorage"); on != document.end() && on->is_boolean() && on->get<bool>()) into.turnOnStorage = true;
    using fusionframework::catalog::MergeSection;
    if (const auto homes = document.find("homes"); homes != document.end())
        MergeSection(into.homes, *homes, [](const nlohmann::json& entry, const std::string&) -> std::optional<std::string> {
            const auto network = NetworkIndex(entry);
            return network ? std::optional<std::string>{ std::string(kNetworks[*network]) } : std::nullopt;
        });
    if (const auto members = document.find("members"); members != document.end())
        MergeSection(into.members, *members, [](const nlohmann::json& entry, const std::string&) -> std::optional<Key> {
            const auto form = Form(entry);
            return form ? std::optional<Key>{ Key{ form->plugin, form->id } } : std::nullopt;
        });
    return true;
}

}  // namespace fusionframework::stash::catalog
