#pragma once
// Pure rules of the model swap service (src/modelswap): catalog parsing, mesh path spelling and the per-thread swap scope.

#include "fusionframework/PluginCatalogRules.h"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fusionframework::modelswap {
using Models = std::unordered_map<std::string, std::string>;

struct Skin {
    std::string plugin;
    std::uint32_t objectID{};
    Models models;
};

struct Active {
    std::array<const Models*, 4> models{};
    std::size_t count{};
};

// Function-local so the thread-local stays out of the DLL's export list.
inline Active& ActiveModels()
{
    thread_local Active active;
    return active;
}

class Scope {
public:
    explicit Scope(const Active& next) : previous_(std::exchange(ActiveModels(), next)) {}
    ~Scope() { ActiveModels() = previous_; }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
private:
    Active previous_;
};

// The model DB's own spelling: lowercase, backslashes, relative to Meshes\.
inline std::string NormalizeMeshPath(std::string_view path)
{
    std::string result;
    result.reserve(path.size());
    for (const char c : path) result.push_back(c == '/' ? '\\' : static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c));
    constexpr std::string_view meshes = "meshes\\";
    if (result.starts_with(meshes)) result.erase(0, meshes.size());
    return result;
}

// Documents apply in load order; a later plugin's skin replaces the earlier one with the same form.
inline std::vector<Skin> ParseCatalog(const std::vector<nlohmann::json>& documents)
{
    std::vector<Skin> skins;
    std::map<std::pair<std::string, std::uint32_t>, nlohmann::json> rows;
    const auto keyOf = [](const nlohmann::json& entry, const std::string&) -> std::optional<std::pair<std::string, std::uint32_t>> {
        const auto form = entry.find("form");
        if (form == entry.end() || !form->is_string()) return std::nullopt;
        const auto key = catalog::ParseFormKey(form->get<std::string>());
        if (!key) return std::nullopt;
        return std::make_pair(key->plugin, key->id);
    };
    for (const auto& document : documents) {
        if (document.value("version", 0) != 1) continue;
        if (const auto found = document.find("skins"); found != document.end()) catalog::MergeSection(rows, *found, keyOf);
    }
    for (const auto& [key, row] : rows) {
        Skin skin{key.first, key.second, {}};
        for (const auto& pair : row.value("models", nlohmann::json::array())) {
            if (!pair.is_array() || pair.size() != 2 || !pair[0].is_string() || !pair[1].is_string()) continue;
            auto original = NormalizeMeshPath(pair[0].get<std::string>());
            auto replacement = NormalizeMeshPath(pair[1].get<std::string>());
            if (!original.empty() && !replacement.empty() && original != replacement)
                skin.models.try_emplace(std::move(original), std::move(replacement));
        }
        if (!skin.plugin.empty() && skin.objectID && !skin.models.empty()) skins.push_back(std::move(skin));
    }
    return skins;
}

// FO76 lets one skin occupy a weapon at a time; with several, the first attached wins.
inline const std::string* FindReplacement(std::span<const Models* const> active, std::string_view path)
{
    if (active.empty() || path.empty()) return nullptr;
    const auto key = NormalizeMeshPath(path);
    for (const auto* models : active)
        if (const auto found = models->find(key); found != models->end()) return &found->second;
    return nullptr;
}
}
