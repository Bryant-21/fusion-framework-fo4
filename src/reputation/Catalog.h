#pragma once
// The JSON catalog contract (catalogs/schema.json), parsed and validated without the engine so the tests run every
// shipped catalog through it. Form keys stay strings here; Registry resolves them in game.
#include "Rules.h"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace fusionframework::reputation::catalog
{
    enum class Model { kTiers, kFameInfamy };

    // fame, infamy, threshold_mixed / _good / _bad, fame_pct, infamy_pct
    enum FameSlot : std::uint32_t { kFame, kInfamy, kMixedAxis, kGoodAxis, kBadAxis, kFamePct, kInfamyPct, kFameSlots };
    inline constexpr std::array<const char*, kFameSlots> kFameSlotNames{ "fame", "infamy", "threshold_mixed",
        "threshold_good", "threshold_bad", "fame_pct", "infamy_pct" };

    // A fame_infamy level threshold: fixed points, or a GLOB form key read whenever the level is needed.
    struct Threshold
    {
        float points{};
        std::string global;
    };

    struct Faction
    {
        std::string id, name, group, icon, note;
        std::string display;  // the catalog's free-form `display` object as JSON text, "" when absent
        Model model{ Model::kTiers };
        bool hidden{};
        std::vector<std::string> replaces;  // faction keys left undeclared while this one's plugin is loaded
        std::string actorValue;  // tiers storage, "" = co-save
        float min{ -100 }, max{ 100 }, start{};
        std::vector<Tier> tiers;
        float maximum{};                                 // fame_infamy; 0 with thresholds = the last threshold
        std::vector<Threshold> thresholds;               // fame_infamy levels 1..3; empty = 15/50/100% of maximum
        std::array<std::string, kFameSlots> fameValues;  // fame_infamy storage, "" = co-save / not written
        std::vector<std::string> members, crimeFactions;
        float killMember{}, killMemberHostile{}, crimeViolent{}, crimeNonviolent{};
        std::optional<float> hostileBelow;
    };

    struct Effects
    {
        std::vector<std::pair<std::string, float>> reputation;  // faction key "Plugin.esm/id" -> amount
        float karma{};
    };

    struct QuestStage { std::string quest; std::uint16_t stage{}; Effects effects; };
    struct Kill { std::string victim; bool unlessHostile{}; Effects effects; };
    struct Stat { std::string stat; Effects effects; };
    struct Affinity { std::string keyword; Effects effects; };

    struct Catalog
    {
        std::string plugin, group;
        std::vector<std::string> karmaActorValues;
        std::vector<Faction> factions;
        std::vector<QuestStage> questStages;
        std::vector<Kill> kills;
        std::vector<Stat> stats;
        std::vector<Affinity> affinity;
        // Kill karma for actors defined in this file, their own karma (NPC_ form key -> base karma, absent = 0) and
        // which of them are creatures; the player's karma titles when this file brings its game's set.
        std::optional<KillKarma> killKarma;
        std::vector<std::pair<std::string, float>> actorKarma;
        std::vector<std::string> creatures;
        std::optional<KarmaTitles> karmaTitles;
    };

    struct Result
    {
        std::optional<Catalog> catalog;  // empty when anything was wrong
        std::vector<std::string> errors; // "factions[2].tiers: ..."; every problem, not just the first
    };

    Result Parse(const nlohmann::json& json);

    // "XXXXXX:Plugin.esm" -> (object ID, plugin); nullopt when malformed.
    std::optional<std::pair<std::uint32_t, std::string>> SplitFormKey(std::string_view key);

    // A faction key for `ref` written in a catalog of `plugin`: "id" -> "plugin/id", "Other.esm/id" unchanged.
    std::string FactionKey(std::string_view plugin, std::string_view ref);

    // Replaced faction key -> the key that replaces it (callers pass only catalogs whose plugin is loaded). When two
    // factions claim the same key the earlier one keeps it.
    std::map<std::string, std::string> Replacements(std::span<const Catalog> catalogs);
}
