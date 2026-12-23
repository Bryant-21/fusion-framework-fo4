#pragma once
// Pure rules of the shared repair kit list (src/RepairKits.cpp, fusionframework/RepairKits.h). No RE:: types; tested by
// fusionframework_condition_tests.
#include "fusionframework/PluginCatalogRules.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <string>
#include <vector>

namespace fusionframework::condition::repairkits {

// 1 repairs to full, 1.5 overrepairs. The list stores any number so more levels need no new API.
inline bool SupportedLevel(float repairsTo) { return repairsTo == 1.0F || repairsTo == 1.5F; }

struct Row {
    catalog::FormKey item;
    float repairsTo{};
};

// The "repair_kits" rows of one Data/F4SE/Plugins/FusionFramework/RepairKits/<plugin>.json. A bad row is described in
// `errors` and skipped.
inline std::vector<Row> ParseRows(const nlohmann::json& document, std::vector<std::string>& errors)
{
    std::vector<Row> rows;
    const auto list = document.find("repair_kits");
    if (list == document.end() || !list->is_array()) {
        errors.push_back("no \"repair_kits\" list");
        return rows;
    }
    for (std::size_t i = 0; i < list->size(); ++i) {
        const auto& entry = (*list)[i];
        const auto row = "row " + std::to_string(i + 1) + ": ";
        if (!entry.is_object()) {
            errors.push_back(row + "not an object");
            continue;
        }
        const auto item = entry.find("item");
        const auto key = item != entry.end() && item->is_string() ? catalog::ParseFormKey(item->get<std::string>()) : std::nullopt;
        if (!key) {
            errors.push_back(row + "\"item\" must be written Plugin.esp:HEX");
            continue;
        }
        const auto percent = entry.find("repairs_to");
        const auto level = percent != entry.end() && percent->is_number() ? static_cast<float>(percent->get<double>() / 100.0) : 0.0F;
        if (!SupportedLevel(level)) {
            errors.push_back(row + "\"repairs_to\" must be 100 or 150");
            continue;
        }
        rows.push_back({*key, level});
    }
    return rows;
}

enum class AddResult { Added, AlreadyListed, OtherLevel, BadLevel };

// An item is listed once, at the level it was first given; the list keeps the order kits were added in.
template <class Kit>
AddResult Add(std::vector<Kit>& list, const Kit& kit)
{
    if (!SupportedLevel(kit.repairsTo)) return AddResult::BadLevel;
    const auto found = std::ranges::find(list, kit.item, &Kit::item);
    if (found != list.end()) return found->repairsTo == kit.repairsTo ? AddResult::AlreadyListed : AddResult::OtherLevel;
    list.push_back(kit);
    return AddResult::Added;
}

}  // namespace fusionframework::condition::repairkits
