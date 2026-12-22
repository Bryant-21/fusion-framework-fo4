#pragma once
// Karma and reputation rules, engine-free so the tests exercise them directly.
// Fame/infamy values are the FNV GECK defaults (GECK.exe GameSetting constructors): fReputationThresholdOne/Two/Three
// 0.15/0.5/1.0 of the reputation's maximum (REPU DATA), fReputationBumpVeryMinor..VeryMajor 1/2/4/7/12.
// Karma: iKarmaMin/Max -1000/1000; alignments fAlignVeryGoodMinKarma / GoodMin / EvilMax / VeryEvilMax 750/250/-250/-750.
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fusionframework::reputation
{
    inline constexpr std::array kThresholds{ 0.15F, 0.5F, 1.0F };
    inline constexpr std::array kBumps{ 1.0F, 2.0F, 4.0F, 7.0F, 12.0F };
    inline constexpr float kKarmaMin = -1000.0F;
    inline constexpr float kKarmaMax = 1000.0F;

    struct Tier
    {
        float at{};
        std::string label;
    };

    // The standard ladder of a tiers faction (-100..100).
    inline std::vector<Tier> DefaultTiers()
    {
        return { { -100, "Vilified" }, { -75, "Hated" }, { -40, "Shunned" }, { -15, "Neutral" },
                 { 15, "Accepted" }, { 40, "Liked" }, { 75, "Idolized" } };
    }

    // The last tier whose `at` <= value; 0 below every tier.
    inline std::size_t TierIndex(std::span<const Tier> tiers, float value)
    {
        std::size_t index = 0;
        for (std::size_t i = 0; i < tiers.size(); ++i)
            if (tiers[i].at <= value) index = i;
        return index;
    }

    // Where a value sits in its tier: the fraction of the way to the next threshold (1 at the last tier) and the points
    // still missing (0 at the last tier). Below the first threshold it counts as the first tier at 0.
    struct TierPosition
    {
        std::size_t tier{};
        float progress{}, remaining{};
        bool maximum{};
    };

    inline TierPosition TierProgress(std::span<const Tier> tiers, float value)
    {
        if (tiers.empty() || !(value == value)) return {};
        const auto tier = TierIndex(tiers, value);
        if (tier + 1 == tiers.size()) return { tier, 1.0F, 0.0F, true };
        const float lower = tiers[tier].at, upper = tiers[tier + 1].at;
        return { tier, std::clamp((value - lower) / (upper - lower), 0.0F, 1.0F), std::max(0.0F, upper - value), false };
    }

    // GetReputationThreshold axes (its second parameter).
    enum Axis : std::int32_t { kMixed = 0, kGood = 1, kBad = 2 };

    // 0 none, 1 Accepted / Shunned, 2 Liked / Hated, 3 Idolized / Vilified.
    inline std::int32_t Level(float value, float maximum)
    {
        if (maximum <= 0.0F) return 0;
        std::int32_t level = 0;
        // As a fraction, like GetReputationPct: 15 of 100 must reach 0.15F exactly.
        for (const float threshold : kThresholds) level += value / maximum >= threshold ? 1 : 0;
        return level;
    }

    // The same levels against a faction's own fame/infamy points (REPUTATION.esm's per-faction ranges).
    inline std::int32_t LevelAt(float value, const std::array<float, 3>& points)
    {
        std::int32_t level = 0;
        for (const float point : points) level += value >= point ? 1 : 0;
        return level;
    }

    // AddReputation / RemoveReputation amount 1..5 in points; a negative amount is the same bump the other way.
    inline float Bump(std::int32_t amount)
    {
        const auto tier = amount < 0 ? -amount : amount;
        if (tier < 1 || tier > static_cast<std::int32_t>(kBumps.size())) return 0.0F;
        return amount < 0 ? -kBumps[tier - 1] : kBumps[tier - 1];
    }

    struct Rank
    {
        std::array<std::int32_t, 3> axes{ 1, 1, 1 };  // GetReputationThreshold per Axis
        const char* title = "Neutral";
    };

    // The FNV fame x infamy grid. GetReputationThreshold returns 1 on every axis while both are 0, else 2..6 on
    // the axis the title sits on and 0 on the other two.
    inline Rank RankOfLevels(std::int32_t f, std::int32_t i)
    {
        if (f == 0 && i == 0) return {};
        struct Cell { Axis axis; std::int32_t value; const char* title; };
        static constexpr Cell grid[4][4]{
            { { kMixed, 1, "Neutral" }, { kBad, 4, "Shunned" }, { kBad, 5, "Hated" }, { kBad, 6, "Vilified" } },
            { { kGood, 4, "Accepted" }, { kMixed, 3, "Mixed" }, { kBad, 2, "Sneering Punk" }, { kBad, 3, "Merciful Thug" } },
            { { kGood, 5, "Liked" }, { kGood, 2, "Smiling Troublemaker" }, { kMixed, 4, "Unpredictable" }, { kMixed, 2, "Soft-Hearted Devil" } },
            { { kGood, 6, "Idolized" }, { kGood, 3, "Good Natured Rascal" }, { kMixed, 2, "Dark Hero" }, { kMixed, 5, "Wild Child" } },
        };
        const auto& cell = grid[f][i];
        Rank rank{ { 0, 0, 0 }, cell.title };
        rank.axes[cell.axis] = cell.value;
        return rank;
    }

    inline Rank RankOf(float fame, float infamy, float maximum) { return RankOfLevels(Level(fame, maximum), Level(infamy, maximum)); }

    inline float Pct(float value, float maximum) { return maximum > 0.0F ? value / maximum : 0.0F; }

    inline float ClampKarma(float value) { return std::clamp(value, kKarmaMin, kKarmaMax); }

    inline const char* Alignment(float karma)
    {
        if (karma >= 750.0F) return "Very Good";
        if (karma >= 250.0F) return "Good";
        if (karma > -250.0F) return "Neutral";
        if (karma > -750.0F) return "Evil";
        return "Very Evil";
    }

    // FusionPapyrus_GetBaseKarma (JIP SetBaseKarma) returns its default when no script set the base actor's karma.
    inline constexpr std::int32_t kNoBaseKarma = (std::numeric_limits<std::int32_t>::min)();
    inline std::optional<float> KarmaOverride(std::int32_t value)
    {
        return value == kNoBaseKarma ? std::nullopt : std::optional<float>(static_cast<float>(value));
    }

    // Kill karma by the victim's alignment (FNV / FO3 fKarmaModKillingEvilActor, fKarmaModMurdering*): an evil victim
    // pays out on any kill; the others cost karma only when the kill is a murder, a creature at its own rate whatever
    // its alignment. The defaults are for actors with no karma of their own (Fallout 4's): a murder costs what FO4's
    // Murders stat did.
    struct KillKarma
    {
        float veryGood{ -100.0F }, good{ -100.0F }, neutral{ -100.0F }, evil{}, veryEvil{}, creature{ -100.0F };
    };

    inline float KillKarmaFor(const KillKarma& table, float victimKarma, bool creature, bool murder)
    {
        if (victimKarma <= -750.0F) return table.veryEvil;
        if (victimKarma <= -250.0F) return table.evil;
        if (!murder) return 0.0F;
        if (creature) return table.creature;
        if (victimKarma >= 750.0F) return table.veryGood;
        if (victimKarma >= 250.0F) return table.good;
        return table.neutral;
    }

    // Karma titles per player level (sKarmicTitleGood|Neutral|Evil01..30): Good from 250 karma, Evil from -250 down,
    // Neutral between; levels past the last title keep it.
    using KarmaTitles = std::array<std::vector<std::string>, 3>;

    inline const char* KarmaTitle(const KarmaTitles& titles, float karma, std::int32_t level)
    {
        const auto& column = titles[karma >= 250.0F ? 0 : karma > -250.0F ? 1 : 2];
        if (column.empty()) return "";
        return column[static_cast<std::size_t>(std::clamp<std::int32_t>(level, 1, static_cast<std::int32_t>(column.size())) - 1)].c_str();
    }

    // FalloutNV.esm's titles over the GECK defaults. FNV leaves Good 28 blank; Broken Steel's "Lightbringer" fills it.
    inline KarmaTitles FnvKarmaTitles()
    {
        return { {
            { "Samaritan", "Martyr", "Sentinel", "Defender", "Dignitary", "Peacekeeper", "Ranger of the Wastes", "Protector",
              "Desert Avenger", "Exemplar", "Vegas Crusader", "Paladin", "Mojave Legend", "Shield of Hope", "Vegas Legend",
              "Hero of the Wastes", "Paragon", "Wasteland Savior", "Saint", "Guardian of the Wastes", "Restorer of Faith",
              "Model of Selflessness", "Shepherd", "Friend of the People", "Champion of Justice", "Symbol of Order",
              "Herald of Tranquility", "Lightbringer", "Savior of the Damned", "Messiah" },
            { "Drifter", "Renegade", "Seeker", "Wanderer", "Citizen", "Adventurer", "Vagabond of the Wastes", "Mercenary",
              "Desert Scavenger", "Observer", "Vegas Councillor", "Keeper", "Mojave Myth", "Pinnacle of Survival", "Vegas Myth",
              "Strider of the Wastes", "Beholder", "Wasteland Watcher", "Super-Human", "Renegade of the Wastes",
              "Soldier of Fortune", "Profiteer", "Egocentric", "Loner", "Hero for Hire", "Model of Apathy",
              "Person of Refinement", "Moneygrubber", "Gray Stranger", "True Mortal" },
            { "Grifter", "Outlaw", "Opportunist", "Plunderer", "Fat Cat", "Marauder", "Pirate of the Wastes", "Betrayer",
              "Desert Terror", "Ne'er-do-well", "Vegas Crimelord", "Defiler", "Mojave Boogeyman", "Sword of Despair",
              "Vegas Boogeyman", "Villain of the Wastes", "Fiend", "Wasteland Destroyer", "Evil Incarnate",
              "Scourge of the Wastes", "Architect of Doom", "Bringer of Sorrow", "Deceiver", "Consort of Discord",
              "Stuff of Nightmares", "Agent of Chaos", "Instrument of Ruin", "Soultaker", "Demon Spawn", "Devil" },
        } };
    }

    // A fame/infamy faction takes a signed amount: positive adds fame, negative adds infamy.
    struct FameInfamyDelta { float fame{}, infamy{}; };
    inline FameInfamyDelta SplitAmount(float amount) { return amount >= 0.0F ? FameInfamyDelta{ amount, 0.0F } : FameInfamyDelta{ 0.0F, -amount }; }

    // Global karma's start of session: ours, unless ours is still 0 while a mirrored actor value (a converted FNV/FO3
    // AVKarma, an older Legends save) already holds karma.
    inline float AdoptKarma(float ours, std::span<const float> mirrors)
    {
        if (ours != 0.0F) return ours;
        for (const float mirror : mirrors)
            if (mirror != 0.0F) return ClampKarma(mirror);
        return ours;
    }

    // The new base value that moves the current value (base + modifiers) to `target`.
    inline float BaseFor(float base, float current, float target) { return base + (target - current); }
}
