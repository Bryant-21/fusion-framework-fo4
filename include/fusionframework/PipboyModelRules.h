#pragma once
// Pure rules of the Pip-Boy model registry (src/PipboyModels.cpp): catalog merge, addon priority and the
// arm-graph keyword decision. No RE:: types; tested by fusionframework_pipboy_tests.
#include "fusionframework/PluginCatalogRules.h"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fusionframework::pipboy {

// Catalog keys are "XXXXXX:Plugin.ext" (object id first), like the item-icon catalogs.
inline std::optional<catalog::FormKey> ParseKey(std::string_view text)
{
    const auto colon = text.find(':');
    if (colon == std::string_view::npos) return std::nullopt;
    auto key = catalog::ParseFormKey(std::string(text.substr(colon + 1)) + ":" + std::string(text.substr(0, colon)));
    if (key && key->id > 0xFFFFFF) return std::nullopt;
    return key;
}

struct ModelEntry {
    std::string id;
    std::string name;
    catalog::FormKey addon;                            // ARMA added to the Pip-Boy ARMO
    catalog::FormKey omod;                             // workbench model mod; must SET ARMO property 7 (AddonIndex)
    std::optional<catalog::FormKey> actorKeyword;      // mirrored onto the player; gates the arm subgraph
    std::optional<catalog::FormKey> paintAttachPoint;  // exposed by the model mod
    std::string style;                                 // FusionHUD sStyle name for UI mods ("fo4", "fo76", "fnv", "fo3")
};

struct Catalog {
    std::optional<catalog::FormKey> slot;  // the shared "Model" attach point; the first document that names one wins
    std::vector<catalog::FormKey> armorKeywords;
    std::vector<ModelEntry> models;        // first registration order; a later entry with the same id replaces in place
    std::vector<std::string> errors;
};

namespace detail {
inline std::optional<catalog::FormKey> OptionalKey(const nlohmann::json& entry, const char* field, bool& bad)
{
    const auto found = entry.find(field);
    if (found == entry.end()) return std::nullopt;
    auto key = found->is_string() ? ParseKey(found->get<std::string>()) : std::nullopt;
    if (!key) bad = true;
    return key;
}
}

// One catalog document (Data/F4SE/Plugins/FusionFramework/PipboyModels/<plugin>.json); apply in load order.
inline void Merge(Catalog& into, std::string_view plugin, const nlohmann::json& document)
{
    const auto error = [&](std::string what) { into.errors.push_back(std::string(plugin) + ": " + std::move(what)); };
    if (const auto slot = document.find("slot"); slot != document.end()) {
        const auto key = slot->is_string() ? ParseKey(slot->get<std::string>()) : std::nullopt;
        if (!key) error("bad slot");
        else if (!into.slot) into.slot = key;
    }
    if (const auto keywords = document.find("armorKeywords"); keywords != document.end() && keywords->is_array()) {
        for (const auto& text : *keywords) {
            const auto key = text.is_string() ? ParseKey(text.get<std::string>()) : std::nullopt;
            if (!key) error("bad armor keyword");
            else if (std::find(into.armorKeywords.begin(), into.armorKeywords.end(), *key) == into.armorKeywords.end())
                into.armorKeywords.push_back(*key);
        }
    }
    const auto models = document.find("models");
    if (models == document.end() || !models->is_array()) return;
    for (const auto& entry : *models) {
        if (!entry.is_object() || !entry.contains("id") || !entry["id"].is_string()) {
            error("model without an id");
            continue;
        }
        const auto id = entry["id"].get<std::string>();
        const auto existing = std::find_if(into.models.begin(), into.models.end(), [&](const auto& m) { return m.id == id; });
        if (entry.value("remove", false)) {
            if (existing != into.models.end()) into.models.erase(existing);
            continue;
        }
        bool bad = false;
        const auto addon = detail::OptionalKey(entry, "addon", bad);
        const auto omod = detail::OptionalKey(entry, "omod", bad);
        ModelEntry model{id, entry.value("name", id), {}, {}, detail::OptionalKey(entry, "actorKeyword", bad),
                         detail::OptionalKey(entry, "paintAttachPoint", bad), entry.value("style", "")};
        if (bad || !addon || !omod) {
            error("model " + id + " has a missing or bad form key");
            continue;
        }
        model.addon = *addon;
        model.omod = *omod;
        if (existing != into.models.end()) *existing = std::move(model);
        else into.models.push_back(std::move(model));
    }
}

// TESObjectARMO::AddToBiped always adds the index-0 addon (the vanilla Pip-Boy 3000) before the fitted index, and
// BipedAnim::SetBipedPart keeps the addon already in a slot on a priority tie. A model addon therefore needs a
// strictly higher priority; nullopt when none exists.
inline std::optional<std::uint8_t> PriorityOver(std::uint8_t incumbent, std::uint8_t challenger)
{
    if (challenger > incumbent) return challenger;
    if (incumbent == UINT8_MAX) return std::nullopt;
    return static_cast<std::uint8_t>(incumbent + 1);
}

struct Observed {
    bool worn{};
    bool instanceHasKeyword{};
    bool playerHasKeyword{};
    bool pipboyMenuOpen{};
    bool inPowerArmor{};
    bool inFurniture{};
};

enum class Action { None, Wait, AddKeyword, RemoveKeyword };

// Per model actor keyword. The Pip-Boy arm graph is picked from the player's actor keywords when the graph is
// built, so the player keyword has to mirror the worn instance. Menus, power armor and furniture all drive the
// Pip-Boy graph, so swapping it under them is deferred.
inline Action Decide(const Observed& seen)
{
    const bool wanted = seen.worn && seen.instanceHasKeyword;
    if (wanted == seen.playerHasKeyword) return Action::None;
    if (seen.pipboyMenuOpen || seen.inPowerArmor || seen.inFurniture) return Action::Wait;
    return wanted ? Action::AddKeyword : Action::RemoveKeyword;
}

inline std::string_view WaitReason(const Observed& seen)
{
    if (seen.pipboyMenuOpen) return "Pip-Boy menu";
    if (seen.inPowerArmor) return "power armor";
    if (seen.inFurniture) return "furniture";
    return "";
}

// The poll re-decides several times a second while a change is pending; only a new decision reaches the log.
class DecisionLog {
public:
    bool Changed(Action action, std::string_view reason)
    {
        if (logged_ && action == action_ && reason == reason_) return false;
        logged_ = true;
        action_ = action;
        reason_ = reason;
        return true;
    }

    void Reset() { logged_ = false; }

private:
    bool logged_{};
    Action action_{};
    std::string_view reason_;
};
}
