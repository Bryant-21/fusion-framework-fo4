#include "Catalog.h"

#include <algorithm>
#include <charconv>
#include <format>
#include <set>
#include <string_view>

namespace fusionframework::reputation::catalog
{
    namespace
    {
        using Json = nlohmann::json;

        bool IsPluginName(std::string_view name)
        {
            if (name.empty() || name.find_first_of(":/\\") != std::string_view::npos) return false;
            const auto dot = name.rfind('.');
            if (dot == std::string_view::npos) return false;
            std::string extension(name.substr(dot + 1));
            std::ranges::transform(extension, extension.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            return extension == "esm" || extension == "esp" || extension == "esl";
        }

        bool IsId(std::string_view id)
        {
            return !id.empty() && std::ranges::all_of(id, [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; });
        }

        struct Reader
        {
            std::vector<std::string>& errors;

            void Error(std::string_view path, std::string_view message) { errors.push_back(std::format("{}: {}", path, message)); }

            // Unknown keys are errors, so a typo never silently does nothing.
            void Keys(const Json& object, std::string_view path, std::initializer_list<std::string_view> allowed)
            {
                for (const auto& [key, value] : object.items())
                    if (std::ranges::find(allowed, key) == allowed.end()) Error(path, std::format("unknown key \"{}\"", key));
            }

            std::string String(const Json& object, std::string_view path, const char* key, bool required)
            {
                const auto found = object.find(key);
                if (found == object.end()) {
                    if (required) Error(path, std::format("\"{}\" is required", key));
                    return {};
                }
                if (!found->is_string()) {
                    Error(std::format("{}.{}", path, key), "must be a string");
                    return {};
                }
                return found->get<std::string>();
            }

            float Number(const Json& object, std::string_view path, const char* key, float fallback)
            {
                const auto found = object.find(key);
                if (found == object.end()) return fallback;
                if (!found->is_number()) {
                    Error(std::format("{}.{}", path, key), "must be a number");
                    return fallback;
                }
                return found->get<float>();
            }

            std::string FormKey(const Json& value, std::string_view path)
            {
                if (!value.is_string() || !SplitFormKey(value.get<std::string>())) {
                    Error(path, std::format("must be a form key \"XXXXXX:Plugin.esm\", got {}", value.dump()));
                    return {};
                }
                return value.get<std::string>();
            }

            std::string OptionalFormKey(const Json& object, std::string_view path, const char* key)
            {
                const auto found = object.find(key);
                return found == object.end() ? std::string{} : FormKey(*found, std::format("{}.{}", path, key));
            }

            std::vector<std::string> FormKeys(const Json& object, std::string_view path, const char* key)
            {
                std::vector<std::string> keys;
                const auto found = object.find(key);
                if (found == object.end()) return keys;
                if (!found->is_array()) {
                    Error(std::format("{}.{}", path, key), "must be an array of form keys");
                    return keys;
                }
                for (std::size_t i = 0; i < found->size(); ++i)
                    if (auto formKey = FormKey((*found)[i], std::format("{}.{}[{}]", path, key, i)); !formKey.empty()) keys.push_back(std::move(formKey));
                return keys;
            }

            const Json* Array(const Json& object, const char* key)
            {
                const auto found = object.find(key);
                if (found == object.end()) return nullptr;
                if (!found->is_array()) {
                    Error(key, "must be an array");
                    return nullptr;
                }
                return &*found;
            }

            Effects ReadEffects(const Json& rule, std::string_view path, std::string_view plugin)
            {
                Effects effects;
                effects.karma = Number(rule, path, "karma", 0.0F);
                if (const auto found = rule.find("reputation"); found != rule.end()) {
                    if (!found->is_object()) Error(std::format("{}.reputation", path), "must be an object of faction -> amount");
                    else {
                        for (const auto& [ref, amount] : found->items()) {
                            const auto slash = ref.find('/');
                            const bool ok = slash == std::string::npos ? IsId(ref) : IsPluginName(std::string_view(ref).substr(0, slash)) && IsId(std::string_view(ref).substr(slash + 1));
                            if (!ok) Error(std::format("{}.reputation", path), std::format("\"{}\" is not a faction id or \"Plugin.esm/id\"", ref));
                            else if (!amount.is_number()) Error(std::format("{}.reputation.{}", path, ref), "must be a number");
                            else effects.reputation.emplace_back(FactionKey(plugin, ref), amount.get<float>());
                        }
                    }
                }
                if (effects.reputation.empty() && effects.karma == 0.0F) Error(path, "changes nothing: give \"reputation\" or a nonzero \"karma\"");
                return effects;
            }

            Faction ReadFaction(const Json& row, std::string_view path)
            {
                Faction faction;
                if (!row.is_object()) {
                    Error(path, "must be an object");
                    return faction;
                }
                Keys(row, path, { "id", "name", "group", "icon", "model", "hidden", "replaces", "actor_value", "min", "max", "start",
                                  "tiers", "maximum", "thresholds", "actor_values", "members", "kill_member", "kill_member_hostile",
                                  "crime_factions", "crime_violent", "crime_nonviolent", "hostile_below", "note", "display" });
                faction.id = String(row, path, "id", true);
                if (!faction.id.empty() && !IsId(faction.id)) Error(std::format("{}.id", path), "use only a-z, 0-9 and _");
                faction.name = String(row, path, "name", true);
                faction.group = String(row, path, "group", false);
                faction.icon = String(row, path, "icon", false);
                faction.note = String(row, path, "note", false);
                if (const auto display = row.find("display"); display != row.end()) {
                    if (display->is_object()) faction.display = display->dump();
                    else Error(std::format("{}.display", path), "must be an object");
                }
                if (const auto hidden = row.find("hidden"); hidden != row.end()) {
                    if (hidden->is_boolean()) faction.hidden = hidden->get<bool>();
                    else Error(std::format("{}.hidden", path), "must be true or false");
                }
                if (const auto replaces = row.find("replaces"); replaces != row.end()) {
                    if (!replaces->is_array()) Error(std::format("{}.replaces", path), "must be an array of \"Plugin.esm/id\"");
                    else {
                        for (std::size_t i = 0; i < replaces->size(); ++i) {
                            const auto& ref = (*replaces)[i];
                            const auto text = ref.is_string() ? ref.get<std::string>() : std::string{};
                            const auto slash = text.find('/');
                            if (slash == std::string::npos || !IsPluginName(std::string_view(text).substr(0, slash)) || !IsId(std::string_view(text).substr(slash + 1)))
                                Error(std::format("{}.replaces[{}]", path, i), std::format("must be \"Plugin.esm/id\", got {}", ref.dump()));
                            else faction.replaces.push_back(text);
                        }
                    }
                }
                const auto model = String(row, path, "model", true);
                if (model == "fame_infamy") faction.model = Model::kFameInfamy;
                else if (model != "tiers" && !model.empty()) Error(std::format("{}.model", path), "must be \"tiers\" or \"fame_infamy\"");
                faction.members = FormKeys(row, path, "members");
                faction.crimeFactions = FormKeys(row, path, "crime_factions");
                faction.killMember = Number(row, path, "kill_member", 0.0F);
                faction.killMemberHostile = Number(row, path, "kill_member_hostile", 0.0F);
                faction.crimeViolent = Number(row, path, "crime_violent", 0.0F);
                faction.crimeNonviolent = Number(row, path, "crime_nonviolent", 0.0F);
                if (row.contains("hostile_below")) faction.hostileBelow = Number(row, path, "hostile_below", 0.0F);
                if (faction.model == Model::kTiers) {
                    for (const auto* key : { "maximum", "thresholds", "actor_values" })
                        if (row.contains(key)) Error(path, std::format("\"{}\" belongs to a fame_infamy faction", key));
                    faction.actorValue = OptionalFormKey(row, path, "actor_value");
                    faction.min = Number(row, path, "min", -100.0F);
                    faction.max = Number(row, path, "max", 100.0F);
                    faction.start = Number(row, path, "start", 0.0F);
                    if (faction.min >= faction.max) Error(path, "\"min\" must be below \"max\"");
                    if (faction.start < faction.min || faction.start > faction.max) Error(std::format("{}.start", path), "must be within min..max");
                    if (const auto tiers = row.find("tiers"); tiers == row.end()) faction.tiers = DefaultTiers();
                    else if (!tiers->is_array() || tiers->empty()) Error(std::format("{}.tiers", path), "must be a non-empty array");
                    else {
                        for (std::size_t i = 0; i < tiers->size(); ++i) {
                            const auto& tier = (*tiers)[i];
                            const auto tierPath = std::format("{}.tiers[{}]", path, i);
                            if (!tier.is_object() || !tier.contains("at") || !tier["at"].is_number() || !tier.contains("label") || !tier["label"].is_string()) {
                                Error(tierPath, "must be {\"at\": number, \"label\": string}");
                                continue;
                            }
                            Keys(tier, tierPath, { "at", "label" });
                            faction.tiers.push_back({ tier["at"].get<float>(), tier["label"].get<std::string>() });
                        }
                        if (std::ranges::adjacent_find(faction.tiers, [](const Tier& a, const Tier& b) { return a.at >= b.at; }) != faction.tiers.end())
                            Error(std::format("{}.tiers", path), "\"at\" must be strictly ascending");
                    }
                } else {
                    for (const auto* key : { "actor_value", "min", "max", "start", "tiers" })
                        if (row.contains(key)) Error(path, std::format("\"{}\" belongs to a tiers faction", key));
                    if (const auto thresholds = row.find("thresholds"); thresholds != row.end()) {
                        const auto thresholdsPath = std::format("{}.thresholds", path);
                        if (!thresholds->is_array() || thresholds->size() != 3) Error(thresholdsPath, "must be 3 entries (levels 1, 2, 3), each a number or a GLOB form key");
                        else {
                            for (std::size_t i = 0; i < 3; ++i) {
                                const auto& entry = (*thresholds)[i];
                                if (entry.is_number()) faction.thresholds.push_back({ entry.get<float>(), {} });
                                else faction.thresholds.push_back({ 0.0F, FormKey(entry, std::format("{}[{}]", thresholdsPath, i)) });
                            }
                            for (std::size_t i = 1; i < 3; ++i) {
                                const auto& a = faction.thresholds[i - 1];
                                const auto& b = faction.thresholds[i];
                                if (a.global.empty() && b.global.empty() && a.points >= b.points) Error(thresholdsPath, "numbers must be strictly ascending");
                            }
                        }
                    }
                    faction.maximum = Number(row, path, "maximum", 0.0F);
                    if (faction.maximum < 0.0F || (faction.maximum == 0.0F && faction.thresholds.empty()))
                        Error(std::format("{}.maximum", path), "a fame_infamy faction needs a positive maximum or \"thresholds\"");
                    if (const auto values = row.find("actor_values"); values != row.end()) {
                        const auto valuesPath = std::format("{}.actor_values", path);
                        if (!values->is_object()) Error(valuesPath, "must be an object");
                        else {
                            Keys(*values, valuesPath, { "fame", "infamy", "threshold_mixed", "threshold_good", "threshold_bad", "fame_pct", "infamy_pct" });
                            for (std::uint32_t slot = 0; slot < kFameSlots; ++slot)
                                faction.fameValues[slot] = OptionalFormKey(*values, valuesPath, kFameSlotNames[slot]);
                            if (faction.fameValues[kFame].empty() || faction.fameValues[kInfamy].empty())
                                Error(valuesPath, "\"fame\" and \"infamy\" are required");
                        }
                    }
                    if (faction.hostileBelow && (*faction.hostileBelow < 1 || *faction.hostileBelow > 3))
                        Error(std::format("{}.hostile_below", path), "a fame_infamy faction takes an infamy level 1..3");
                }
                return faction;
            }
        };
    }

    std::optional<std::pair<std::uint32_t, std::string>> SplitFormKey(std::string_view key)
    {
        const auto colon = key.find(':');
        if (colon == std::string_view::npos || colon == 0 || colon > 6) return std::nullopt;
        std::uint32_t local{};
        const auto [end, error] = std::from_chars(key.data(), key.data() + colon, local, 16);
        const auto plugin = key.substr(colon + 1);
        if (error != std::errc{} || end != key.data() + colon || local == 0 || !IsPluginName(plugin)) return std::nullopt;
        return std::pair{ local, std::string(plugin) };
    }

    std::string FactionKey(std::string_view plugin, std::string_view ref)
    {
        return ref.find('/') == std::string_view::npos ? std::format("{}/{}", plugin, ref) : std::string(ref);
    }

    std::map<std::string, std::string> Replacements(std::span<const Catalog> catalogs)
    {
        std::map<std::string, std::string> replaced;
        for (const auto& catalog : catalogs)
            for (const auto& faction : catalog.factions)
                for (const auto& key : faction.replaces) replaced.try_emplace(key, FactionKey(catalog.plugin, faction.id));
        return replaced;
    }

    Result Parse(const Json& json)
    {
        Result result;
        Reader read{ result.errors };
        if (!json.is_object()) {
            read.Error("$", "a catalog is a JSON object");
            return result;
        }
        read.Keys(json, "$", { "$schema", "plugin", "group", "karma_actor_values", "factions", "quest_stages", "kills", "stats", "affinity",
                               "kill_karma", "actor_karma", "creatures", "karma_titles" });
        Catalog catalog;
        catalog.plugin = read.String(json, "$", "plugin", true);
        if (!catalog.plugin.empty() && !IsPluginName(catalog.plugin)) read.Error("plugin", "must be a plugin file name (.esm/.esp/.esl)");
        catalog.group = read.String(json, "$", "group", false);
        if (catalog.group.empty()) catalog.group = catalog.plugin;
        catalog.karmaActorValues = read.FormKeys(json, "$", "karma_actor_values");

        std::set<std::string> ids;
        if (const auto* factions = read.Array(json, "factions")) {
            for (std::size_t i = 0; i < factions->size(); ++i) {
                auto faction = read.ReadFaction((*factions)[i], std::format("factions[{}]", i));
                if (!faction.id.empty() && !ids.insert(faction.id).second) read.Error(std::format("factions[{}].id", i), std::format("\"{}\" is used twice", faction.id));
                if (faction.group.empty()) faction.group = catalog.group;
                catalog.factions.push_back(std::move(faction));
            }
        }
        // A reference to this file's own faction must name one it declares; other files are checked in game.
        const auto checkRefs = [&](const Effects& effects, std::string_view path) {
            const auto own = catalog.plugin + "/";
            for (const auto& [key, amount] : effects.reputation)
                if (key.starts_with(own) && !ids.contains(key.substr(own.size()))) read.Error(path, std::format("no faction \"{}\" in this file", key.substr(own.size())));
        };
        const auto rules = [&](const char* name, std::initializer_list<std::string_view> keys, auto&& each) {
            const auto* array = read.Array(json, name);
            if (!array) return;
            for (std::size_t i = 0; i < array->size(); ++i) {
                const auto& rule = (*array)[i];
                const auto path = std::format("{}[{}]", name, i);
                if (!rule.is_object()) {
                    read.Error(path, "must be an object");
                    continue;
                }
                std::vector<std::string_view> allowed{ "reputation", "karma", "note" };
                allowed.insert(allowed.end(), keys.begin(), keys.end());
                for (const auto& [key, value] : rule.items())
                    if (std::ranges::find(allowed, key) == allowed.end()) read.Error(path, std::format("unknown key \"{}\"", key));
                auto effects = read.ReadEffects(rule, path, catalog.plugin);
                checkRefs(effects, path);
                each(rule, path, std::move(effects));
            }
        };
        rules("quest_stages", { "quest", "stage" }, [&](const Json& rule, const std::string& path, Effects effects) {
            QuestStage stage{ read.FormKey(rule.value("quest", Json{}), path + ".quest"), 0, std::move(effects) };
            const auto found = rule.find("stage");
            if (found == rule.end() || !found->is_number_integer() || found->get<std::int64_t>() < 0 || found->get<std::int64_t>() > 65535)
                read.Error(path + ".stage", "must be an integer 0..65535");
            else stage.stage = static_cast<std::uint16_t>(found->get<std::int64_t>());
            catalog.questStages.push_back(std::move(stage));
        });
        rules("kills", { "victim", "unless_hostile" }, [&](const Json& rule, const std::string& path, Effects effects) {
            Kill kill{ read.FormKey(rule.value("victim", Json{}), path + ".victim"), false, std::move(effects) };
            if (const auto found = rule.find("unless_hostile"); found != rule.end()) {
                if (found->is_boolean()) kill.unlessHostile = found->get<bool>();
                else read.Error(path + ".unless_hostile", "must be true or false");
            }
            catalog.kills.push_back(std::move(kill));
        });
        rules("stats", { "stat" }, [&](const Json& rule, const std::string& path, Effects effects) {
            catalog.stats.push_back({ read.String(rule, path, "stat", true), std::move(effects) });
        });
        rules("affinity", { "keyword" }, [&](const Json& rule, const std::string& path, Effects effects) {
            catalog.affinity.push_back({ read.FormKey(rule.value("keyword", Json{}), path + ".keyword"), std::move(effects) });
        });
        if (const auto found = json.find("kill_karma"); found != json.end()) {
            if (!found->is_object()) read.Error("kill_karma", "must be an object");
            else {
                read.Keys(*found, "kill_karma", { "very_good", "good", "neutral", "evil", "very_evil", "creature", "note" });
                KillKarma table;
                for (const auto& [key, field] : { std::pair{ "very_good", &table.veryGood }, std::pair{ "good", &table.good },
                         std::pair{ "neutral", &table.neutral }, std::pair{ "evil", &table.evil }, std::pair{ "very_evil", &table.veryEvil },
                         std::pair{ "creature", &table.creature } }) {
                    if (!found->contains(key)) read.Error("kill_karma", std::format("\"{}\" is required", key));
                    else *field = read.Number(*found, "kill_karma", key, 0.0F);
                }
                catalog.killKarma = table;
            }
        }
        if (const auto found = json.find("actor_karma"); found != json.end()) {
            if (!found->is_object()) read.Error("actor_karma", "must be an object of NPC_ form key -> karma");
            else {
                for (const auto& [key, value] : found->items()) {
                    const auto path = std::format("actor_karma.{}", key);
                    if (read.FormKey(Json(key), path).empty()) continue;
                    if (value.is_number()) catalog.actorKarma.emplace_back(key, value.get<float>());
                    else read.Error(path, "must be a number");
                }
            }
        }
        catalog.creatures = read.FormKeys(json, "$", "creatures");
        if (const auto found = json.find("karma_titles"); found != json.end()) {
            if (!found->is_object()) read.Error("karma_titles", "must be an object");
            else {
                read.Keys(*found, "karma_titles", { "good", "neutral", "evil" });
                KarmaTitles titles;
                constexpr std::array columns{ "good", "neutral", "evil" };
                for (std::size_t c = 0; c < columns.size(); ++c) {
                    const auto column = found->find(columns[c]);
                    if (column == found->end() || !column->is_array() || column->empty() || !std::ranges::all_of(*column, [](const Json& t) { return t.is_string(); }))
                        read.Error(std::format("karma_titles.{}", columns[c]), "must be a non-empty array of titles, one per level from 1");
                    else for (const auto& title : *column) titles[c].push_back(title.get<std::string>());
                }
                catalog.karmaTitles = std::move(titles);
            }
        }
        if (result.errors.empty()) result.catalog = std::move(catalog);
        return result;
    }
}
