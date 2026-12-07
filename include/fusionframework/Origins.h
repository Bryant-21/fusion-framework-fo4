#pragma once
// Race origins: the race of a converted game the player picked while staying FO4's human. Catalogs in
// Data/F4SE/Plugins/FusionFramework/Origins/ (docs/origins.md). With no choice made, nothing is changed.
// Game thread.
#include <nlohmann/json.hpp>

#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::origins {
struct Origin {
    std::string key;      // "<plugin, lowercase>/<id>"
    std::string plugin;   // file name as the load order spells it
    nlohmann::json data;  // the catalog entry, unknown keys included
};

// Loaded plugins' origins, in load order, then file order.
std::vector<Origin> List();
// "" for none, or for a choice whose plugin is gone.
std::string Current();
// "" for none. False when no loaded catalog has `key`.
bool Set(std::string_view key);
// Applies the stored choice again, for a changed sex or setting.
void Refresh();
}
