#pragma once
// Engine-free layer bookkeeping (fusionframework/WorkshopLayers.h), tested by fusionframework_workshop_tests.
#include "fusionframework/WorkshopLayers.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::workshop::layers {
struct Layer {
    std::uint32_t id{};
    std::string name;
    bool operator==(const Layer&) const = default;
};

// Trimmed, control characters dropped, at most kMaxName bytes without splitting a character.
inline std::string CleanName(std::string_view text)
{
    std::string name;
    for (const char c : text)
        if (static_cast<unsigned char>(c) >= 0x20 && c != 0x7F) name += c;
    const auto first = name.find_first_not_of(' ');
    if (first == std::string::npos) return {};
    name = name.substr(first, name.find_last_not_of(' ') - first + 1);
    if (name.size() > kMaxName) {
        auto cut = static_cast<std::size_t>(kMaxName);
        while (cut && (static_cast<unsigned char>(name[cut]) & 0xC0) == 0x80) --cut;
        name.resize(cut);
    }
    return name;
}

struct Settlement {
    std::vector<Layer> layers;  // the default layer is not listed
    std::uint32_t active{kDefault};
    std::uint32_t next{1};
    std::map<std::uint32_t, std::uint32_t> members;  // ref -> layer, default-layer refs absent

    bool Has(std::uint32_t id) const { return id == kDefault || std::ranges::find(layers, id, &Layer::id) != layers.end(); }

    std::optional<std::uint32_t> Create(std::string_view name)
    {
        if (layers.size() >= kMaxLayers) return std::nullopt;
        const auto id = next++;
        auto clean = CleanName(name);
        layers.push_back({id, clean.empty() ? "Layer " + std::to_string(id) : std::move(clean)});
        active = id;
        return id;
    }

    bool Rename(std::uint32_t id, std::string_view name)
    {
        const auto found = std::ranges::find(layers, id, &Layer::id);
        auto clean = CleanName(name);
        if (found == layers.end() || clean.empty()) return false;
        found->name = std::move(clean);
        return true;
    }

    bool Activate(std::uint32_t id)
    {
        if (!Has(id)) return false;
        active = id;
        return true;
    }

    void Assign(std::uint32_t ref, std::uint32_t layer)
    {
        if (!ref || !Has(layer)) return;
        if (layer == kDefault) members.erase(ref);
        else members[ref] = layer;
    }

    void Forget(std::uint32_t ref) { members.erase(ref); }

    std::uint32_t LayerOf(std::uint32_t ref) const
    {
        const auto found = members.find(ref);
        return found != members.end() ? found->second : kDefault;
    }

    std::vector<std::uint32_t> Members(std::uint32_t id) const
    {
        std::vector<std::uint32_t> refs;
        for (const auto& [ref, layer] : members)
            if (layer == id) refs.push_back(ref);
        return refs;
    }
};

using Library = std::map<std::uint32_t, Settlement>;  // by workshop reference

inline nlohmann::json Encode(const Library& library)
{
    auto settlements = nlohmann::json::array();
    for (const auto& [workshop, settlement] : library) {
        if (settlement.layers.empty()) continue;
        auto layers = nlohmann::json::array();
        for (const auto& layer : settlement.layers) layers.push_back({{"id", layer.id}, {"name", layer.name}});
        auto members = nlohmann::json::array();
        for (const auto& [ref, layer] : settlement.members) members.push_back({ref, layer});
        settlements.push_back({{"workshop", workshop}, {"active", settlement.active}, {"next", settlement.next}, {"layers", layers}, {"members", members}});
    }
    return settlements;
}

// `resolve` maps a saved form id to this load order's, or 0 when its plugin is gone.
template <class Resolve>
std::optional<Library> Decode(const nlohmann::json& source, Resolve resolve)
{
    const auto number = [](const nlohmann::json& value) { return value.is_number_unsigned() && value <= UINT32_MAX; };
    if (!source.is_array()) return std::nullopt;
    Library library;
    for (const auto& entry : source) {
        if (!entry.is_object() || !number(entry.value("workshop", nlohmann::json{})) || !number(entry.value("active", nlohmann::json{})) ||
            !number(entry.value("next", nlohmann::json{})) || !entry.value("layers", nlohmann::json{}).is_array() ||
            !entry.value("members", nlohmann::json{}).is_array())
            return std::nullopt;
        Settlement settlement;
        settlement.next = entry["next"].get<std::uint32_t>();
        for (const auto& layer : entry["layers"]) {
            if (!layer.is_object() || !number(layer.value("id", nlohmann::json{})) || !layer.value("name", nlohmann::json{}).is_string()) return std::nullopt;
            const auto id = layer["id"].get<std::uint32_t>();
            if (id == kDefault || id >= settlement.next || settlement.Has(id) || settlement.layers.size() >= kMaxLayers) return std::nullopt;
            settlement.layers.push_back({id, CleanName(layer["name"].get<std::string>())});
        }
        settlement.active = settlement.Has(entry["active"].get<std::uint32_t>()) ? entry["active"].get<std::uint32_t>() : kDefault;
        for (const auto& member : entry["members"]) {
            if (!member.is_array() || member.size() != 2 || !number(member[0]) || !number(member[1])) return std::nullopt;
            settlement.Assign(resolve(member[0].get<std::uint32_t>()), member[1].get<std::uint32_t>());
        }
        if (const auto workshop = resolve(entry["workshop"].get<std::uint32_t>())) library[workshop] = std::move(settlement);
    }
    return library;
}
}
