#pragma once
// kNVSE-style clip overrides (docs/animation-bridge.md "Clip overrides"): the converter's clip tables and the override
// registry, engine-free so the host tests (tests/animation/ClipOverrideTests.cpp) cover them.

#include <algorithm>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <nlohmann/json.hpp>

namespace bridge::clips
{
    // A script path as kNVSE resolves it: lower case, backslashes, relative to meshes\.
    inline std::string NormalizePath(std::string_view path)
    {
        std::string out(path);
        std::ranges::transform(out, out.begin(), [](char c) { return c == '/' ? '\\' : static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c); });
        while (out.starts_with('\\')) {
            out.erase(0, 1);
        }
        for (const std::string_view prefix : { "data\\", "meshes\\" }) {
            if (out.starts_with(prefix)) {
                out.erase(0, prefix.size());
            }
        }
        return out;
    }

    inline std::string Folder(std::string_view source)
    {
        const auto slash = source.rfind('\\');
        return std::string(slash == std::string_view::npos ? std::string_view{} : source.substr(0, slash));
    }

    inline bool IsFile(std::string_view source) { return source.ends_with(".kf"); }

    // kNVSE's override scopes (its Overrides::Source): one form (a reference, a weapon, a base NPC or a race), every form
    // of a plugin, or everyone.
    enum class Scope : std::uint8_t
    {
        Form,
        Plugin,
        Everyone,
    };

    struct TextKey
    {
        float time{};
        std::string value;
    };

    // One clause of an AnimGroupOverride condition the converter compiled from kNVSE's script text (the table's "when"):
    // the value of fn compared with value; every clause of a condition must hold. kNVSE asks when it picks a clip, so the
    // bridge evaluates at the clip generator's binding (an attack or reload), not on a timer.
    //   ammo       GetCurrentAmmoRounds: rounds in the equipped weapon's clip
    //   random     GetRandomPercent: 0..99, rolled per evaluation
    //   perk       HasPerk form: 1 when the subject (the actor, or the player with "player") has it
    //   health     GetWeaponHealthPerc: the equipped weapon's condition, 100 without one
    //   mod_slots  EquippedWeaponHasModType: 1 when a mod sits in one of the weapon's FNV mod slots (0-2) of that type
    //   creature   GetIsCreature: 0 for a human
    struct Clause
    {
        std::string fn;
        std::string op{ "!=" };
        double value{};
        std::string form;  // perk: "XXXXXX:Plugin.esm" in the converted load order
        std::uint32_t formID{};  // the form, resolved when the table loads
        bool player{};
        std::vector<int> slots;
    };
    using Condition = std::vector<Clause>;

    inline bool Compare(double left, std::string_view op, double right)
    {
        if (op == "==") return left == right;
        if (op == "!=") return left != right;
        if (op == "<") return left < right;
        if (op == "<=") return left <= right;
        if (op == ">") return left > right;
        if (op == ">=") return left >= right;
        throw std::invalid_argument("unknown condition operator " + std::string(op));
    }

    inline bool Holds(const Condition& condition, const std::function<double(const Clause&)>& valueOf)
    {
        return std::ranges::all_of(condition, [&](const Clause& clause) { return Compare(valueOf(clause), clause.op, clause.value); });
    }

    struct ClipEntry
    {
        std::string source;  // normalized script path of the KF
        bool firstPerson{};
        std::string clip;                   // FO4 HKX the converter wrote, meshes-relative
        std::vector<std::string> replaces;  // FO4 clip names (lower case) the override stands in for
        std::vector<TextKey> textKeys;
    };

    // A registration kNVSE makes from meshes\AnimGroupOverride, in its load order.
    struct FileOverride
    {
        Scope scope{ Scope::Everyone };
        std::string form;      // Scope::Form: "XXXXXX:Plugin.esm" in the converted load order (a form list stands for its forms)
        std::string plugin;    // Scope::Plugin
        std::string required;  // a JSON entry's mod: kNVSE skips the entry unless it is loaded
        std::string origin;    // the folder, relative to AnimGroupOverride
        std::string condition; // a JSON entry's condition, NVSE script text
        std::optional<Condition> when;  // the converter's compiled condition; a condition without one stays off
        std::vector<std::pair<std::string, bool>> sources;  // normalized KF, first person; later ones go on top
    };

    struct Table
    {
        std::string plugin;
        std::vector<ClipEntry> clips;
        std::vector<FileOverride> files;
    };

    // The table BACUP writes to Data/F4SE/Plugins/FusionFramework/AnimationBridge/kNVSE/<plugin>.json:
    // { "plugin": "X.esp", "clips": [ { "source": "characters\\_male\\x\\mtforward.kf", "first_person": false,
    //   "clip": "Actors\\Character\\Animations\\...\\mtforward.hkx", "replaces": ["WalkForward"],
    //   "text_keys": [[0.0, "Enum: Left"]] } ],
    //   "overrides": [ { "scope": "form", "form": "000014:Fallout4.esm", "origin": "tnw", "condition": "...",
    //   "requires": "X.esm", "sources": [ { "source": "animgroupoverride\\tnw\\_male\\mtidle.kf", "first_person": false } ] } ] }
    // ("scope" is "form", "plugin" with a "plugin" field, or "everyone"; a conditional row adds the compiled
    // "when": [ { "fn": "ammo", "op": "==", "value": 1 } ], see Clause). Throws on a malformed file.
    inline Table ParseTable(std::string_view text)
    {
        const auto json = nlohmann::json::parse(text);
        Table table{ json.at("plugin").get<std::string>(), {} };
        for (const auto& row : json.at("clips")) {
            ClipEntry entry{ NormalizePath(row.at("source").get<std::string>()), row.value("first_person", false),
                row.at("clip").get<std::string>(), {}, {} };
            for (const auto& name : row.value("replaces", nlohmann::json::array())) {
                entry.replaces.push_back(NormalizePath(name.get<std::string>()));
            }
            for (const auto& key : row.value("text_keys", nlohmann::json::array())) {
                entry.textKeys.push_back({ key.at(0).get<float>(), key.at(1).get<std::string>() });
            }
            table.clips.push_back(std::move(entry));
        }
        for (const auto& row : json.value("overrides", nlohmann::json::array())) {
            const auto scope = row.at("scope").get<std::string>();
            FileOverride entry{ scope == "form" ? Scope::Form : scope == "plugin" ? Scope::Plugin : Scope::Everyone, row.value("form", ""),
                NormalizePath(row.value("plugin", "")), row.value("requires", ""), row.value("origin", ""), row.value("condition", ""), {}, {} };
            if (const auto when = row.find("when"); when != row.end()) {
                Condition condition;
                for (const auto& clause : *when) {
                    Clause parsed{ .fn = clause.at("fn").get<std::string>(), .op = clause.value("op", "!="), .value = clause.value("value", 0.0),
                        .form = clause.value("form", ""), .player = clause.value("player", false), .slots = clause.value("slots", std::vector<int>{}) };
                    Compare(0, parsed.op, 0);  // throws on an unknown operator
                    condition.push_back(std::move(parsed));
                }
                entry.when = std::move(condition);
            }
            if (scope != "form" && scope != "plugin" && scope != "everyone") {
                throw std::invalid_argument("unknown override scope " + scope);
            }
            for (const auto& source : row.at("sources")) {
                entry.sources.emplace_back(NormalizePath(source.at("source").get<std::string>()), source.value("first_person", false));
            }
            table.files.push_back(std::move(entry));
        }
        return table;
    }

    // A registration: a script command's or an AnimGroupOverride folder's KF.
    struct Override
    {
        Scope scope{ Scope::Everyone };
        std::uint32_t form{};
        std::string plugin;  // Scope::Plugin, lower case
        bool firstPerson{};
        std::string source;
        std::shared_ptr<const Condition> when;  // an AnimGroupOverride condition: the registration plays only while it holds
    };

    // kNVSE's folder conditions: a KF under one of these subfolders plays only while the actor matches.
    enum class FolderCondition : std::uint8_t
    {
        None,
        Mod1,
        Mod2,
        Mod3,
        Hurt,
        Human,
        Male,
        Female,
    };

    inline FolderCondition FolderConditionOf(std::string_view source)
    {
        constexpr std::pair<std::string_view, FolderCondition> kFolders[] = {
            { "\\mod1\\", FolderCondition::Mod1 }, { "\\mod2\\", FolderCondition::Mod2 }, { "\\mod3\\", FolderCondition::Mod3 },
            { "\\hurt\\", FolderCondition::Hurt }, { "\\human\\", FolderCondition::Human }, { "\\male\\", FolderCondition::Male },
            { "\\female\\", FolderCondition::Female },
        };
        for (const auto& [folder, condition] : kFolders) {
            if (source.find(folder) != std::string_view::npos) {
                return condition;
            }
        }
        return FolderCondition::None;
    }

    // What an override can match on one actor: its reference, equipped weapon, base NPC and race, the plugins of
    // those forms (lower case, same order), and the folder-condition facts.
    struct Identity
    {
        std::uint32_t actor{};
        std::uint32_t weapon{};
        std::uint32_t base{};
        std::uint32_t race{};
        std::vector<std::string> plugins;
        bool female{};
        bool human{};
        bool hurt{};
    };

    inline bool Matches(FolderCondition condition, const Identity& identity)
    {
        switch (condition) {
        case FolderCondition::Male:
            return !identity.female;
        case FolderCondition::Female:
            return identity.female;
        case FolderCondition::Human:
            return identity.human;
        case FolderCondition::Hurt:
            return identity.hurt;
        case FolderCondition::Mod1:
        case FolderCondition::Mod2:
        case FolderCondition::Mod3:
            return false;  // FNV weapon mod slots: game state, ImpliedCondition asks it
        default:
            return true;
        }
    }

    // What kNVSE reads from a KF's own place and name: a Mod1-3 folder plays while that FNV mod slot holds a mod, a
    // `_partial` reload while rounds are left in the clip. Null when neither.
    inline const Condition* ImpliedCondition(std::string_view source)
    {
        static const Condition kMods[3] = {
            { { .fn = "mod_slots", .op = "==", .value = 1, .slots = { 0 } } },
            { { .fn = "mod_slots", .op = "==", .value = 1, .slots = { 1 } } },
            { { .fn = "mod_slots", .op = "==", .value = 1, .slots = { 2 } } },
        };
        static const Condition kPartial{ { .fn = "ammo", .op = ">", .value = 0 } };
        switch (FolderConditionOf(source)) {
        case FolderCondition::Mod1:
            return &kMods[0];
        case FolderCondition::Mod2:
            return &kMods[1];
        case FolderCondition::Mod3:
            return &kMods[2];
        default:
            break;
        }
        const auto slash = source.rfind('\\');
        return source.substr(slash == std::string_view::npos ? 0 : slash + 1).find("_partial") != std::string_view::npos ? &kPartial : nullptr;
    }

    // The override stack, in kNVSE's order: a form's registrations before a plugin's, a plugin's before everyone's
    // (forms tried as reference, weapon, base, race; plugins in that order); within one of them the latest
    // registration first (scripts register after the AnimGroupOverride files load, so they win there), and the first
    // whose KF stands in for the clip and whose folder condition holds plays.
    class Registry
    {
    public:
        // Returns whether anything changed. Registering again puts the override on top.
        bool Set(const Override& key, bool enable)
        {
            const auto found = std::ranges::find_if(entries, [&](const Override& entry) { return Same(entry, key); });
            const bool existed = found != entries.end();
            if (existed) {
                entries.erase(found);
            }
            if (enable) {
                entries.push_back(key);
            }
            return existed || enable;
        }

        // holds answers a registration's condition (none given: a conditional registration never plays).
        const ClipEntry* Match(const std::vector<ClipEntry>& clips, const Identity& identity, bool firstPerson, std::string_view name,
            const std::function<bool(const Condition&)>& holds = {}) const
        {
            std::vector<std::uint32_t> forms;
            for (const auto form : { identity.actor, identity.weapon, identity.base, identity.race }) {
                if (form && std::ranges::find(forms, form) == forms.end()) {
                    forms.push_back(form);
                }
            }
            for (const auto form : forms) {
                if (const auto* clip = Top(clips, identity, firstPerson, name, holds, [&](const Override& key) { return key.scope == Scope::Form && key.form == form; })) {
                    return clip;
                }
            }
            std::vector<std::string_view> plugins;
            for (const auto& plugin : identity.plugins) {
                if (!plugin.empty() && std::ranges::find(plugins, plugin) == plugins.end()) {
                    plugins.push_back(plugin);
                }
            }
            for (const auto plugin : plugins) {
                if (const auto* clip = Top(clips, identity, firstPerson, name, holds, [&](const Override& key) { return key.scope == Scope::Plugin && key.plugin == plugin; })) {
                    return clip;
                }
            }
            return Top(clips, identity, firstPerson, name, holds, [](const Override& key) { return key.scope == Scope::Everyone; });
        }

        [[nodiscard]] bool Empty() const { return entries.empty(); }

        [[nodiscard]] const std::vector<Override>& Entries() const { return entries; }

    private:
        static bool Same(const Override& a, const Override& b)
        {
            return a.scope == b.scope && a.form == b.form && a.plugin == b.plugin && a.firstPerson == b.firstPerson && a.source == b.source && a.when == b.when;
        }

        template <class Scoped>
        const ClipEntry* Top(const std::vector<ClipEntry>& clips, const Identity& identity, bool firstPerson, std::string_view name,
            const std::function<bool(const Condition&)>& holds, Scoped&& scoped) const
        {
            // entries are in registration order
            for (auto entry = entries.rbegin(); entry != entries.rend(); ++entry) {
                const auto* implied = ImpliedCondition(entry->source);
                if (entry->firstPerson != firstPerson || !scoped(*entry) || (!implied && !bridge::clips::Matches(FolderConditionOf(entry->source), identity))) {
                    continue;
                }
                const auto clip = std::ranges::find_if(clips, [&](const ClipEntry& clip) {
                    return clip.source == entry->source && clip.firstPerson == firstPerson && std::ranges::find(clip.replaces, name) != clip.replaces.end();
                });
                // the condition last: it reads game state
                const auto holdsAll = [&](const Condition* condition) { return !condition || (holds && holds(*condition)); };
                if (clip != clips.end() && holdsAll(implied) && holdsAll(entry->when.get())) {
                    return &*clip;
                }
            }
            return nullptr;
        }

        std::vector<Override> entries;
    };

    // The table entries a script path names for a perspective: one KF, or every KF of a folder (kNVSE loads a folder's
    // KFs as one batch).
    inline std::vector<const ClipEntry*> Resolve(const std::vector<ClipEntry>& clips, std::string_view path, bool firstPerson)
    {
        const auto source = NormalizePath(path);
        std::vector<const ClipEntry*> out;
        for (const auto& clip : clips) {
            if (clip.firstPerson == firstPerson && (IsFile(source) ? clip.source == source : Folder(clip.source) == source)) {
                out.push_back(&clip);
            }
        }
        return out;
    }

    // PlayAnimationPath names a KF either perspective may own; the asked one first.
    inline const ClipEntry* ResolvePlay(const std::vector<ClipEntry>& clips, std::string_view path, bool firstPerson)
    {
        const auto source = NormalizePath(path);
        const ClipEntry* other = nullptr;
        for (const auto& clip : clips) {
            if (clip.source == source) {
                if (clip.firstPerson == firstPerson) {
                    return &clip;
                }
                other = &clip;
            }
        }
        return other;
    }
}
