#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "fusionframework/ReputationAPI.h"
#include "../GameIDs.h"
#include "Registry.h"
#include "Catalog.h"
#include "Rules.h"
#include "Settings.h"

#include <RE/A/ActorValueEvents.h>
#include <RE/T/TESDeathEvent.h>
#include <RE/T/TESQuestStageEvent.h>
#include <RE/T/TESTrackedStatsEvent.h>

#include "fusionframework/FormLookup.h"
#include "fusionframework/Paths.h"

#include <array>
#include <atomic>
#include <cmath>
#include <deque>
#include <fstream>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

// One registry for every faction any catalog, BACUP conversion or script declares. Dormant (no event sinks, no
// settings page, nothing for a UI to show) until a catalog names a loaded plugin or a mod registers a faction. Values live on the player as actor
// values where the catalog names one (saves keep them, conditions read them) and in the co-save otherwise. Every write
// goes through Write*, which records a change for the UI; writes another script makes to a tracked actor value are
// noticed through the player's ActorValueChangedEvent and recorded the same way.
namespace fusionframework::reputation::registry
{
    namespace
    {
        using catalog::FameSlot;
        using catalog::Model;

        constexpr std::size_t kChangesKept = 64;

        struct Faction
        {
            catalog::Faction def;
            std::string key;
            bool catalogOwned{};
            RE::ActorValueInfo* value{};  // tiers storage
            std::array<RE::ActorValueInfo*, catalog::kFameSlots> fame{};
            std::array<RE::TESGlobal*, 3> thresholdGlobals{};
            std::vector<RE::TESFaction*> members, crimeFactions;
            std::array<float, 2> saved{};  // co-save: value (tiers) or fame, infamy
            bool hostile{};                // this mod turned the member factions hostile
            std::vector<RE::TESFaction*> madeHostile;  // the members it flipped; ones already enemies stay as found
        };

        struct Rule
        {
            catalog::Effects effects;
            std::string source;  // for the log
        };

        struct KillRule
        {
            RE::TESForm* victim{};
            bool unlessHostile{};
            Rule rule;
        };

        struct Bounty { std::uint32_t violent{}, nonViolent{}; };

        std::recursive_mutex lock;
        std::vector<std::unique_ptr<Faction>> factions;
        // Tier lists SetTiers replaced: queued changes and API callers hold their labels for the session.
        std::deque<std::vector<Tier>> retiredTiers;
        std::unordered_map<std::string, std::size_t> byKey;
        std::unordered_map<RE::TESFormID, std::size_t> byFameValue;
        std::unordered_map<RE::TESFormID, float> tracked;  // last known value of every storage actor value
        // Lock-free prefilter for the AV sink: a bit per (id % size), set when an id is first tracked, never cleared.
        std::array<std::atomic<bool>, 1024> trackedBits{};

        void Track(RE::TESFormID id, float value)
        {
            tracked[id] = value;
            trackedBits[id % trackedBits.size()].store(true, std::memory_order_relaxed);
        }
        std::map<std::string, std::string> replacedBy;     // a catalog's `replaces`: undeclared key -> its stand-in

        RE::ActorValueInfo* karmaValue{};
        std::vector<RE::ActorValueInfo*> karmaMirrors;
        float savedKarma{};

        std::unordered_map<RE::TESFormID, std::vector<std::pair<std::uint16_t, Rule>>> questStages;
        std::vector<KillRule> kills;
        std::unordered_map<std::string, std::vector<Rule>> stats;
        std::unordered_map<RE::TESFormID, std::vector<Rule>> affinity;
        std::unordered_map<const RE::TESFaction*, Bounty> bounties;
        std::unordered_set<RE::TESFormID> killed;
        std::unordered_map<RE::TESFormID, float> actorKarma;   // catalogs' actor_karma
        std::unordered_set<RE::TESFormID> creatures;
        std::unordered_map<std::string, KillKarma> killKarma;  // by the lower-case plugin that defines the victim
        KarmaTitles karmaTitles = FnvKarmaTitles();
        std::string titlesFrom;                                // the catalog whose titles replaced FNV's
        std::pair<RE::TESFormID, std::uint16_t> lastStage{};
        // Co-save values whose faction a script registers only after the load.
        std::unordered_map<std::string, std::pair<std::array<float, 2>, bool>> pending;

        std::mutex changeLock;
        std::deque<FusionReputationChange> changes;
        std::uint64_t lastSequence{};
        thread_local bool writing{};
        bool ready{};
        bool active{};
        // Between kPreLoadGame and Refresh the game restores saved actor values: none of that is a change.
        bool loading{};

        RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

        std::string Lower(std::string_view text)
        {
            std::string lower(text);
            std::ranges::transform(lower, lower.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
            return lower;
        }

        template <class T>
        T* Lookup(std::string_view key)
        {
            const auto split = catalog::SplitFormKey(key);
            return split ? fusionframework::forms::LookupForm<T>(split->first, split->second) : nullptr;
        }

        float Read(const RE::ActorValueInfo* value)
        {
            auto* player = Player();
            return player && value ? player->GetActorValue(*value) : 0.0F;
        }

        // Sets the current value (base + modifiers), so a script's ModValue on the same actor value is respected.
        void Store(RE::ActorValueInfo* value, float target)
        {
            auto* player = Player();
            if (!player || !value) return;
            writing = true;
            player->SetBaseActorValue(*value, BaseFor(player->GetBaseActorValue(*value), player->GetActorValue(*value), target));
            writing = false;
            Track(value->GetFormID(), target);
        }

        void Push(FusionReputationChange change)
        {
            const std::scoped_lock guard(changeLock);
            change.size = sizeof(change);
            change.sequence = ++lastSequence;
            changes.push_back(change);
            if (changes.size() > kChangesKept) changes.pop_front();
        }

        float Value(const Faction& f) { return f.value ? Read(f.value) : f.saved[0]; }
        float Fame(const Faction& f) { return f.fame[catalog::kFame] ? Read(f.fame[catalog::kFame]) : f.saved[0]; }
        float Infamy(const Faction& f) { return f.fame[catalog::kInfamy] ? Read(f.fame[catalog::kInfamy]) : f.saved[1]; }

        // Read on every use: the owning mod may retune a global threshold.
        std::array<float, 3> Points(const Faction& f)
        {
            std::array<float, 3> points{};
            for (std::size_t i = 0; i < points.size(); ++i) {
                const auto& threshold = f.def.thresholds[i];
                // A global that did not resolve is a level the faction cannot reach.
                points[i] = threshold.global.empty() ? threshold.points :
                    f.thresholdGlobals[i] ? f.thresholdGlobals[i]->GetValue() : std::numeric_limits<float>::infinity();
            }
            return points;
        }

        std::int32_t LevelOf(const Faction& f, float value)
        {
            return f.def.thresholds.empty() ? Level(value, f.def.maximum) : LevelAt(value, Points(f));
        }

        Rank RankFor(const Faction& f, float fame, float infamy) { return RankOfLevels(LevelOf(f, fame), LevelOf(f, infamy)); }

        float Maximum(const Faction& f)
        {
            if (f.def.maximum > 0.0F || f.def.thresholds.empty()) return f.def.maximum;
            const float last = Points(f)[2];
            return std::isfinite(last) ? last : 0.0F;
        }

        const char* Title(const Faction& f)
        {
            if (f.def.model == Model::kTiers) return f.def.tiers[TierIndex(f.def.tiers, Value(f))].label.c_str();
            return RankFor(f, Fame(f), Infamy(f)).title;
        }

        // FNV conditions read the GetReputationThreshold and GetReputationPct values; keep them in step.
        void WriteDerived(const Faction& f)
        {
            if (f.def.model != Model::kFameInfamy) return;
            const float fame = Fame(f), infamy = Infamy(f);
            const auto rank = RankFor(f, fame, infamy);
            for (std::uint32_t axis = 0; axis < 3; ++axis)
                if (auto* value = f.fame[catalog::kMixedAxis + axis]) Store(value, static_cast<float>(rank.axes[axis]));
            if (auto* value = f.fame[catalog::kFamePct]) Store(value, Pct(fame, Maximum(f)));
            if (auto* value = f.fame[catalog::kInfamyPct]) Store(value, Pct(infamy, Maximum(f)));
        }

        bool WantsHostile(const Faction& f)
        {
            if (!f.def.hostileBelow) return false;
            if (f.def.model == Model::kTiers) return Value(f) < *f.def.hostileBelow;
            const auto fame = LevelOf(f, Fame(f)), infamy = LevelOf(f, Infamy(f));
            return infamy >= *f.def.hostileBelow && fame < infamy;
        }

        // TESFaction::GetPCAnEnemy's flag bit.
        constexpr std::uint32_t kPlayerEnemyFlag = 1u << 3;

        // Optional effect: Faction.SetPlayerEnemy on the members, undone only where this mod did it.
        void UpdateHostility(Faction& f)
        {
            const bool want = settings::Get().hostility && WantsHostile(f);
            if (want == f.hostile || f.members.empty()) return;
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) return;
            auto& policy = vm->GetObjectHandlePolicy();
            const auto setEnemy = [&](RE::TESFaction* member) {
                const auto handle = policy.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESFaction>(), member);
                if (handle != policy.EmptyHandle())
                    static_cast<RE::BSScript::IVirtualMachine*>(vm)->DispatchMethodCall(handle, "Faction", "SetPlayerEnemy",
                        RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{}, want);
            };
            if (want) {
                f.madeHostile.clear();
                for (auto* member : f.members) {
                    if (member->data.flags & kPlayerEnemyFlag) continue;
                    setEnemy(member);
                    f.madeHostile.push_back(member);
                }
            } else {
                for (auto* member : f.madeHostile) setEnemy(member);
                f.madeHostile.clear();
            }
            f.hostile = want;
            spdlog::info("{}: members {} hostile to the player", f.key, want ? "turned" : "no longer");
        }

        void Record(Faction& f, std::int32_t isFame, float before, float after, const char* previousTitle)
        {
            WriteDerived(f);
            UpdateHostility(f);
            if (after == before) return;
            FusionReputationChange change{};
            change.kind = FUSIONREP_CHANGE_REPUTATION;
            change.index = static_cast<std::uint32_t>(std::distance(factions.begin(),
                std::ranges::find_if(factions, [&](const auto& p) { return p.get() == &f; })));
            change.fame = isFame;
            change.before = before;
            change.after = after;
            change.title = Title(f);
            if (f.def.model == Model::kTiers) {
                const auto from = TierProgress(f.def.tiers, before), to = TierProgress(f.def.tiers, after);
                change.tierBefore = static_cast<std::int32_t>(from.tier);
                change.tierAfter = static_cast<std::int32_t>(to.tier);
                change.progressBefore = from.progress;
                change.progressAfter = to.progress;
            }
            change.rankChanged = std::string_view(previousTitle) != change.title;
            Push(change);
        }

        // slot: 0 = the tiers value or fame, 1 = infamy.
        void WriteSlot(Faction& f, std::uint32_t slot, float target)
        {
            const std::scoped_lock guard(lock);
            if (!Player()) return;
            const char* previous = Title(f);
            float before{}, after{};
            if (f.def.model == Model::kTiers) {
                before = Value(f);
                after = std::clamp(target, f.def.min, f.def.max);
                if (f.value) Store(f.value, after);
                else f.saved[0] = after;
            } else {
                auto* value = f.fame[slot == 0 ? catalog::kFame : catalog::kInfamy];
                before = slot == 0 ? Fame(f) : Infamy(f);
                after = std::max(0.0F, target);
                if (value) Store(value, after);
                else f.saved[slot] = after;
            }
            Record(f, slot == 0 ? 1 : 0, before, after, previous);
        }

        void AddTo(Faction& f, float amount)
        {
            const std::scoped_lock guard(lock);
            if (amount == 0.0F) return;
            if (f.def.model == Model::kTiers) return WriteSlot(f, 0, Value(f) + amount);
            const auto delta = SplitAmount(amount);
            if (delta.fame > 0.0F) WriteSlot(f, 0, Fame(f) + delta.fame);
            if (delta.infamy > 0.0F) WriteSlot(f, 1, Infamy(f) + delta.infamy);
        }

        float Karma() { return karmaValue ? Read(karmaValue) : savedKarma; }

        // `before`: the value an outside write replaced, when the stored one already shows the new value.
        void SetKarma(float target, bool record, std::optional<float> knownBefore = {})
        {
            const std::scoped_lock guard(lock);
            const float before = knownBefore.value_or(Karma());
            const float after = ClampKarma(target);
            if (karmaValue) Store(karmaValue, after);
            else savedKarma = after;
            for (auto* mirror : karmaMirrors) Store(mirror, after);
            if (!record || after == before) return;
            FusionReputationChange change{};
            change.kind = FUSIONREP_CHANGE_KARMA;
            change.before = before;
            change.after = after;
            change.title = Alignment(after);
            change.rankChanged = std::string_view(Alignment(before)) != change.title;
            Push(change);
        }

        void AddKarma(float amount)
        {
            const std::scoped_lock guard(lock);
            if (amount != 0.0F) SetKarma(Karma() + amount, true);
        }

        Faction* Find(std::string_view key)
        {
            const auto found = byKey.find(std::string(key));
            return found == byKey.end() ? nullptr : factions[found->second].get();
        }

        void Apply(const Rule& rule, bool karmaOn, bool reputationOn)
        {
            const std::scoped_lock guard(lock);
            const float scale = settings::Get().scale;
            if (karmaOn) AddKarma(rule.effects.karma * scale);
            if (!reputationOn) return;
            for (const auto& [key, amount] : rule.effects.reputation) {
                if (auto* f = Find(key)) AddTo(*f, amount * scale);
            }
        }

        void ApplyAll(const std::vector<Rule>& rules)
        {
            const auto& config = settings::Get();
            for (const auto& rule : rules) Apply(rule, config.karma, config.reputation);
        }

        std::size_t Adopt(std::unique_ptr<Faction> faction)
        {
            const auto index = factions.size();
            byKey[faction->key] = index;
            if (auto* fame = faction->fame[catalog::kFame]) byFameValue[fame->GetFormID()] = index;
            if (const auto saved = pending.find(faction->key); saved != pending.end()) {
                faction->saved = saved->second.first;
                faction->hostile = saved->second.second;
                pending.erase(saved);
            } else if (faction->def.model == Model::kTiers) {
                faction->saved[0] = faction->def.start;
            }
            for (auto* value : faction->fame) if (value) Track(value->GetFormID(), Read(value));
            if (faction->value) Track(faction->value->GetFormID(), Read(faction->value));
            factions.push_back(std::move(faction));
            return index;
        }

        std::unique_ptr<Faction> Resolve(const catalog::Catalog& source, const catalog::Faction& def)
        {
            auto f = std::make_unique<Faction>();
            f->def = def;
            f->key = catalog::FactionKey(source.plugin, def.id);
            f->catalogOwned = true;
            if (!def.actorValue.empty() && !(f->value = Lookup<RE::ActorValueInfo>(def.actorValue)))
                spdlog::warn("{}: actor value {} is not loaded; the co-save keeps it", f->key, def.actorValue);
            for (std::uint32_t slot = 0; slot < catalog::kFameSlots; ++slot) {
                if (def.fameValues[slot].empty()) continue;
                if (!(f->fame[slot] = Lookup<RE::ActorValueInfo>(def.fameValues[slot])))
                    spdlog::warn("{}: {} actor value {} is not loaded", f->key, catalog::kFameSlotNames[slot], def.fameValues[slot]);
            }
            // Fame and infamy share one store: both on actor values or both in the co-save.
            if (!f->fame[catalog::kFame] || !f->fame[catalog::kInfamy]) f->fame = {};
            for (std::size_t i = 0; i < def.thresholds.size(); ++i) {
                const auto& global = def.thresholds[i].global;
                if (!global.empty() && !(f->thresholdGlobals[i] = Lookup<RE::TESGlobal>(global)))
                    spdlog::warn("{}: threshold {} global {} is not loaded; level {} is out of reach", f->key, i + 1, global, i + 1);
            }
            for (const auto& [keys, out] : { std::pair{ &def.members, &f->members }, std::pair{ &def.crimeFactions, &f->crimeFactions } }) {
                for (const auto& key : *keys) {
                    if (auto* faction = Lookup<RE::TESFaction>(key)) out->push_back(faction);
                    else spdlog::warn("{}: faction {} is not loaded", f->key, key);
                }
            }
            return f;
        }

        void AddRules(const catalog::Catalog& source, std::string_view file)
        {
            const auto label = [&](std::string_view kind, std::size_t i) { return std::format("{} {}[{}]", file, kind, i); };
            for (std::size_t i = 0; i < source.questStages.size(); ++i) {
                const auto& rule = source.questStages[i];
                if (auto* quest = Lookup<RE::TESQuest>(rule.quest)) questStages[quest->GetFormID()].emplace_back(rule.stage, Rule{ rule.effects, label("quest_stages", i) });
                else spdlog::warn("{}: quest {} is not loaded", label("quest_stages", i), rule.quest);
            }
            for (std::size_t i = 0; i < source.kills.size(); ++i) {
                const auto& rule = source.kills[i];
                auto* victim = Lookup<RE::TESForm>(rule.victim);
                if (victim && (victim->Is(RE::ENUM_FORM_ID::kFACT) || victim->Is(RE::ENUM_FORM_ID::kNPC_) || victim->Is(RE::ENUM_FORM_ID::kACHR)))
                    kills.push_back({ victim, rule.unlessHostile, Rule{ rule.effects, label("kills", i) } });
                else spdlog::warn("{}: victim {} is not a loaded FACT, NPC_ or ACHR", label("kills", i), rule.victim);
            }
            for (std::size_t i = 0; i < source.stats.size(); ++i)
                stats[source.stats[i].stat].push_back(Rule{ source.stats[i].effects, label("stats", i) });
            for (std::size_t i = 0; i < source.affinity.size(); ++i) {
                const auto& rule = source.affinity[i];
                if (auto* keyword = Lookup<RE::BGSKeyword>(rule.keyword)) affinity[keyword->GetFormID()].push_back(Rule{ rule.effects, label("affinity", i) });
                else spdlog::warn("{}: keyword {} is not loaded", label("affinity", i), rule.keyword);
            }
            // The first karma actor value any catalog names stores karma; the rest are kept equal to it.
            for (const auto& key : source.karmaActorValues) {
                auto* value = Lookup<RE::ActorValueInfo>(key);
                if (!value) spdlog::warn("{}: karma actor value {} is not loaded", file, key);
                else if (!karmaValue) karmaValue = value;
                else if (value != karmaValue) karmaMirrors.push_back(value);
            }
            std::size_t missing = 0;
            for (const auto& [key, karma] : source.actorKarma) {
                if (auto* npc = Lookup<RE::TESNPC>(key)) actorKarma[npc->GetFormID()] = karma;
                else ++missing;
            }
            for (const auto& key : source.creatures) {
                if (auto* npc = Lookup<RE::TESNPC>(key)) creatures.insert(npc->GetFormID());
                else ++missing;
            }
            if (missing) spdlog::warn("{}: {} actor_karma / creatures entries are not loaded NPC_ records", file, missing);
            if (source.killKarma) killKarma[Lower(source.plugin)] = *source.killKarma;
            if (source.karmaTitles && titlesFrom.empty()) {
                karmaTitles = *source.karmaTitles;
                titlesFrom = file;
            } else if (source.karmaTitles) spdlog::warn("{}: karma titles already come from {}; these are ignored", file, titlesFrom);
        }

        void LoadCatalogs()
        {
            const auto root = fusionframework::paths::GameRoot() / "Data/F4SE/Plugins/FusionFramework/Reputation";
            std::error_code ec;
            std::vector<std::filesystem::path> paths;
            for (const auto& entry : std::filesystem::directory_iterator(root, ec))
                if (entry.is_regular_file(ec) && entry.path().extension() == ".json") paths.push_back(entry.path());
            std::ranges::sort(paths);
            std::vector<std::string> files;
            std::vector<catalog::Catalog> sources;
            for (const auto& path : paths) {
                const auto file = path.filename().string();
                std::ifstream stream(path, std::ios::binary);
                const auto json = nlohmann::json::parse(stream, nullptr, false);
                if (json.is_discarded()) {
                    spdlog::error("catalog {}: not valid JSON; skipped", file);
                    continue;
                }
                auto parsed = catalog::Parse(json);
                if (!parsed.catalog) {
                    spdlog::error("catalog {}: {} problem(s); skipped", file, parsed.errors.size());
                    for (const auto& error : parsed.errors) spdlog::error("  {}", error);
                    continue;
                }
                if (!fusionframework::forms::LoadedFile(parsed.catalog->plugin)) {
                    spdlog::info("catalog {}: {} is not loaded; skipped", file, parsed.catalog->plugin);
                    continue;
                }
                files.push_back(file);
                sources.push_back(std::move(*parsed.catalog));
            }
            // Before any faction is declared: a replacing catalog may sort after the one it replaces.
            replacedBy = catalog::Replacements(sources);
            for (std::size_t c = 0; c < sources.size(); ++c) {
                const auto& file = files[c];
                const auto& source = sources[c];
                std::size_t added = 0;
                for (const auto& def : source.factions) {
                    if (const auto by = replacedBy.find(catalog::FactionKey(source.plugin, def.id)); by != replacedBy.end()) {
                        spdlog::info("catalog {}: faction {} is replaced by {}; skipped with its rules' reputation", file, by->first, by->second);
                        continue;
                    }
                    auto f = Resolve(source, def);
                    if (byKey.contains(f->key)) {
                        spdlog::warn("catalog {}: faction {} is already declared; skipped", file, f->key);
                        continue;
                    }
                    Adopt(std::move(f));
                    ++added;
                }
                AddRules(source, file);
                spdlog::info("catalog {}: {} factions, {} quest stages, {} kills, {} stats, {} affinity events", file, added,
                    source.questStages.size(), source.kills.size(), source.stats.size(), source.affinity.size());
            }
            // A rule naming a faction no catalog declared does nothing; say so once. A replaced faction was logged above.
            const auto check = [](const Rule& rule) {
                for (const auto& [key, amount] : rule.effects.reputation)
                    if (!byKey.contains(key) && !replacedBy.contains(key)) spdlog::warn("{}: no faction {} is loaded; that part does nothing", rule.source, key);
            };
            for (const auto& [quest, rules] : questStages) for (const auto& [stage, rule] : rules) check(rule);
            for (const auto& kill : kills) check(kill.rule);
        }

        Bounty BountyWith(RE::PlayerCharacter* player, const RE::TESFaction* faction)
        {
            return { player->GetViolentCrimeGoldValue(faction), player->GetNonViolentCrimeGoldValue(faction) };
        }

        void ResetBounties()
        {
            bounties.clear();
            auto* player = Player();
            if (!player) return;
            for (const auto& f : factions)
                for (const auto* faction : f->crimeFactions) bounties[faction] = BountyWith(player, faction);
        }

        // A new or larger bounty with a crime faction is a crime against it; paying one costs nothing.
        // Each bounty is sampled once, so every group mapping a crime faction sees its rise, and the baselines
        // keep moving while reputation is off, so turning it back on charges nothing from that time.
        void PollCrimes()
        {
            auto* player = Player();
            if (!player) return;
            std::unordered_map<const RE::TESFaction*, Bounty> previous;
            for (const auto& f : factions)
                for (const auto* faction : f->crimeFactions)
                    if (!previous.contains(faction)) previous[faction] = std::exchange(bounties[faction], BountyWith(player, faction));
            if (!settings::Get().reputation) return;
            const float scale = settings::Get().scale;
            for (const auto& f : factions) {
                for (const auto* faction : f->crimeFactions) {
                    const auto& now = bounties[faction];
                    const auto& before = previous[faction];
                    const float amount = (now.violent > before.violent ? f->def.crimeViolent : 0.0F) + (now.nonViolent > before.nonViolent ? f->def.crimeNonviolent : 0.0F);
                    if (amount != 0.0F) AddTo(*f, amount * scale);
                }
            }
        }

        // JIP SetBaseKarma, kept by FusionPapyrus per base actor; absent when that library is not loaded.
        static std::optional<float> BaseKarmaOverride(const RE::TESNPC* npc)
        {
            using Fn = std::int32_t (*)(std::uint32_t, std::int32_t);
            static const Fn get = [] {
                const auto module = GetModuleHandleA("FusionPapyrus.dll");
                return module ? reinterpret_cast<Fn>(GetProcAddress(module, "FusionPapyrus_GetBaseKarma")) : nullptr;
            }();
            return get ? KarmaOverride(get(npc->GetFormID(), kNoBaseKarma)) : std::nullopt;
        }

        // The victim's karma (SetBaseKarma, else its catalog's actor_karma, else 0) and the kill rates of the plugin
        // that defines it. A leveled actor's generated base reaches the NPC it was made from through faceNPC.
        struct Victim
        {
            float karma{};
            bool creature{};
            KillKarma rates;
        };

        Victim VictimOf(const RE::Actor* actor)
        {
            Victim victim;
            bool known = false;
            const RE::TESNPC* root = nullptr;
            for (const auto* npc = actor->GetNPC(); npc; npc = npc->faceNPC) {
                root = npc;
                victim.creature = victim.creature || creatures.contains(npc->GetFormID());
                if (known) continue;
                if (const auto set = BaseKarmaOverride(npc)) {
                    victim.karma = *set;
                    known = true;
                } else if (const auto found = actorKarma.find(npc->GetFormID()); found != actorKarma.end()) {
                    victim.karma = found->second;
                    known = true;
                }
            }
            const auto* file = root ? root->GetFile(0) : nullptr;
            if (const auto rates = file ? killKarma.find(Lower(file->GetFilename())) : killKarma.end(); rates != killKarma.end())
                victim.rates = rates->second;
            return victim;
        }

        // FNV's murder: the victim is not hostile and belongs to a faction that tracks crime without ignoring murder.
        // shortcut: reads the base actor's factions and crime faction, not ones a script added at runtime; read
        // ExtraFactionChanges if a converted script's AddToFaction ever matters here.
        bool Murdered(const RE::Actor* actor, bool hostile)
        {
            constexpr std::uint32_t kTrackCrime = 0x40, kIgnoreMurder = 0x80;
            const auto counts = [](const RE::TESFaction* f) { return f && (f->data.flags & kTrackCrime) && !(f->data.flags & kIgnoreMurder); };
            const auto* npc = actor->GetNPC();
            if (hostile || !npc) return false;
            if (counts(npc->crimeFaction)) return true;
            for (const auto& entry : npc->factions)
                if (entry.rank >= 0 && counts(entry.faction)) return true;
            return false;
        }

        bool Matches(const RE::TESForm* victim, RE::Actor* actor)
        {
            if (const auto* faction = victim->As<RE::TESFaction>()) return actor->IsInFaction(faction);
            if (victim->Is(RE::ENUM_FORM_ID::kACHR)) return victim == actor;
            return actor->GetNPC() == victim || actor->GetObjectReference() == victim;
        }

        class Events final :
            public RE::BSTEventSink<RE::TESQuestStageEvent>,
            public RE::BSTEventSink<RE::TESDeathEvent>,
            public RE::BSTEventSink<RE::TESTrackedStatsEvent>,
            public RE::BSTEventSink<RE::ActorValueEvents::ActorValueChangedEvent>
        {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESQuestStageEvent& event, RE::BSTEventSource<RE::TESQuestStageEvent>*) override
            {
                const std::scoped_lock guard(lock);
                // The engine may report one stage more than once; a radiant quest's next run sets other stages first.
                if (std::exchange(lastStage, { event.questFormID, event.stageID }) == std::pair{ event.questFormID, event.stageID })
                    return RE::BSEventNotifyControl::kContinue;
                if (const auto found = questStages.find(event.questFormID); found != questStages.end()) {
                    const auto& config = settings::Get();
                    for (const auto& [stage, rule] : found->second)
                        if (stage == event.stageID) Apply(rule, config.karma, config.reputation);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override
            {
                auto* player = Player();
                auto* actor = event.actorDying ? event.actorDying->As<RE::Actor>() : nullptr;
                if (!player || !actor || actor == player || event.actorKiller.get() != player) return RE::BSEventNotifyControl::kContinue;
                const std::scoped_lock guard(lock);
                if (!killed.insert(actor->GetFormID()).second) return RE::BSEventNotifyControl::kContinue;
                const bool hostile = actor->GetHostileToActor(player);
                const auto& config = settings::Get();
                if (config.reputation) {
                    for (const auto& f : factions) {
                        const float amount = hostile ? f->def.killMemberHostile : f->def.killMember;
                        if (amount != 0.0F && std::ranges::any_of(f->members, [&](const auto* member) { return actor->IsInFaction(member); }))
                            AddTo(*f, amount * config.scale);
                    }
                }
                for (const auto& kill : kills)
                    if (!(kill.unlessHostile && hostile) && Matches(kill.victim, actor)) Apply(kill.rule, config.karma, config.reputation);
                if (config.karma) {
                    const auto victim = VictimOf(actor);
                    AddKarma(KillKarmaFor(victim.rates, victim.karma, victim.creature, Murdered(actor, hostile)) * config.scale);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::TESTrackedStatsEvent& event, RE::BSTEventSource<RE::TESTrackedStatsEvent>*) override
            {
                const std::string_view name = event.stat.c_str() ? event.stat.c_str() : "";
                // Only a crime stat (Assaults, Murders, Items Stolen, Pockets Picked, Trespasses) can raise a bounty.
                static constexpr std::array<std::string_view, 5> crimeStats{ "Assaults", "Murders", "Items Stolen", "Pockets Picked", "Trespasses" };
                const bool crime = std::ranges::find(crimeStats, name) != crimeStats.end();
                const std::scoped_lock guard(lock);
                if (crime) PollCrimes();
                static thread_local std::string key;
                key.assign(name);
                if (const auto found = stats.find(key); found != stats.end()) ApplyAll(found->second);
                return RE::BSEventNotifyControl::kContinue;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::ActorValueEvents::ActorValueChangedEvent& event, RE::BSTEventSource<RE::ActorValueEvents::ActorValueChangedEvent>*) override
            {
                if (writing || !ready || loading || event.owner != Player()) return RE::BSEventNotifyControl::kContinue;
                const auto id = event.actorValue.GetFormID();
                if (!trackedBits[id % trackedBits.size()].load(std::memory_order_relaxed)) return RE::BSEventNotifyControl::kContinue;
                const std::scoped_lock guard(lock);
                const auto last = tracked.find(id);
                if (last == tracked.end()) return RE::BSEventNotifyControl::kContinue;
                const float before = last->second, now = Read(&event.actorValue);
                if (now == before) return RE::BSEventNotifyControl::kContinue;
                last->second = now;
                // Another script (an FO76 reward, a converted quest) wrote a value this mod stores.
                if ((karmaValue && id == karmaValue->GetFormID()) || std::ranges::any_of(karmaMirrors, [&](auto* m) { return m->GetFormID() == id; })) {
                    SetKarma(now, true, before);
                    return RE::BSEventNotifyControl::kContinue;
                }
                for (auto& f : factions) {
                    const bool isValue = f->value == &event.actorValue;
                    const bool isFame = f->fame[catalog::kFame] == &event.actorValue, isInfamy = f->fame[catalog::kInfamy] == &event.actorValue;
                    if (!isValue && !isFame && !isInfamy) continue;
                    // The title before the write, computed from the old value.
                    std::string previous;
                    if (f->def.model == Model::kTiers) previous = f->def.tiers[TierIndex(f->def.tiers, before)].label;
                    else previous = RankFor(*f, isFame ? before : Fame(*f), isInfamy ? before : Infamy(*f)).title;
                    Record(*f, isInfamy ? 0 : 1, before, now, previous.c_str());
                    break;
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        Events events;
        RE::PlayerCharacter* registeredPlayer{};

        void RegisterPlayerSink()
        {
            auto* player = Player();
            if (!active || !player || player == registeredPlayer) return;
            static_cast<RE::BSTEventSource<RE::ActorValueEvents::ActorValueChangedEvent>*>(player)->RegisterSink(&events);
            registeredPlayer = player;
        }

        // The first catalog, registration or karma reward wakes the module: game events, settings page, the UIs' data.
        void Activate()
        {
            if (active || !ready) return;
            active = true;
            if (auto* source = RE::TESQuestStageEvent::GetEventSource()) source->RegisterSink(&events);
            if (auto* source = RE::TESDeathEvent::GetEventSource()) source->RegisterSink(&events);
            using Register = void(RE::BSTEventSink<RE::TESTrackedStatsEvent>*);
            REL::Relocation<Register*> registerStats{ fusionframework::ids::Reputation::RegisterForTrackedStatsEvent };
            registerStats(&events);
            RegisterPlayerSink();
            settings::RegisterPage();
            spdlog::info("karma and reputation: active, {} factions, karma {}", factions.size(), karmaValue ? "on the player" : "in the co-save");
        }

        // ---- Papyrus ----

        // FNV GECK AddReputation / RemoveReputation: amount 1..5 is a bump; the Exact forms add points.
        Faction* ByFame(const RE::ActorValueInfo* fame)
        {
            if (!fame) return nullptr;
            const auto found = byFameValue.find(fame->GetFormID());
            return found == byFameValue.end() ? nullptr : factions[found->second].get();
        }
        void RepAdd(Faction* f, std::int32_t isFame, float amount)
        {
            if (!f) return;
            const std::scoped_lock guard(lock);
            if (isFame) WriteSlot(*f, 0, Fame(*f) + amount);
            else WriteSlot(*f, 1, Infamy(*f) + amount);
        }
        void FnvAdd(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame, std::int32_t amount) { RepAdd(ByFame(rep), isFame, Bump(amount)); }
        void FnvAddExact(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame, float amount) { RepAdd(ByFame(rep), isFame, amount); }
        void FnvRemove(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame, std::int32_t amount) { RepAdd(ByFame(rep), isFame, -Bump(amount)); }
        void FnvRemoveExact(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame, float amount) { RepAdd(ByFame(rep), isFame, -amount); }
        void FnvSet(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame, float value)
        {
            if (auto* f = ByFame(rep)) WriteSlot(*f, isFame ? 0 : 1, value);
        }
        float FnvGet(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame)
        {
            const auto* f = ByFame(rep);
            return f ? (isFame ? Fame(*f) : Infamy(*f)) : 0.0F;
        }
        float FnvGetPct(std::monostate, RE::ActorValueInfo* rep, std::int32_t isFame)
        {
            const auto* f = ByFame(rep);
            return f ? Pct(isFame ? Fame(*f) : Infamy(*f), Maximum(*f)) : 0.0F;
        }
        std::int32_t FnvGetThreshold(std::monostate, RE::ActorValueInfo* rep, std::int32_t axis)
        {
            const auto* f = ByFame(rep);
            if (!f || axis < 0 || axis > 2) return 0;
            return RankFor(*f, Fame(*f), Infamy(*f)).axes[axis];
        }

        float GetKarma(std::monostate) { return Karma(); }
        void RewardKarma(std::monostate, float amount)
        {
            const std::scoped_lock guard(lock);
            Activate();
            AddKarma(amount);
        }
        RE::ActorValueInfo* KarmaValue(std::monostate) { return karmaValue; }
        RE::BSFixedString GetAlignment(std::monostate) { return Alignment(Karma()); }

        bool RegisterTiers(std::string_view key, std::string_view name, std::string_view group, RE::ActorValueInfo* storage, float min, float max, std::vector<Tier> tiers)
        {
            const std::scoped_lock guard(lock);
            const auto slash = key.find('/');
            if (slash == std::string_view::npos || slash == 0 || slash + 1 == key.size() || name.empty() || min >= max) return false;
            if (const auto* existing = Find(key)) return !existing->catalogOwned;
            auto f = std::make_unique<Faction>();
            f->key = key;
            f->def.id = key.substr(slash + 1);
            f->def.name = name;
            f->def.group = group.empty() ? std::string(key.substr(0, slash)) : std::string(group);
            f->def.min = min;
            f->def.max = max;
            f->def.start = std::clamp(0.0F, min, max);
            f->def.tiers = tiers.empty() ? DefaultTiers() : std::move(tiers);
            f->value = storage;
            Adopt(std::move(f));
            spdlog::info("faction {} registered by a script or plugin", key);
            Activate();
            return true;
        }

        bool PapyrusRegister(std::monostate, RE::BSFixedString key, RE::BSFixedString name, RE::BSFixedString group, RE::ActorValueInfo* storage, float min, float max)
        {
            return RegisterTiers(key.c_str(), name.c_str(), group.c_str(), storage, min, max, {});
        }

        bool PapyrusSetTiers(std::monostate, RE::BSFixedString key, std::vector<float> at, std::vector<RE::BSFixedString> labels)
        {
            const std::scoped_lock guard(lock);
            auto* f = Find(key.c_str());
            if (!f || f->catalogOwned || f->def.model != Model::kTiers || at.empty() || at.size() != labels.size()) return false;
            std::vector<Tier> tiers;
            for (std::size_t i = 0; i < at.size(); ++i) {
                if (i > 0 && at[i] <= at[i - 1]) return false;
                tiers.push_back({ at[i], labels[i].c_str() });
            }
            retiredTiers.push_back(std::move(f->def.tiers));
            f->def.tiers = std::move(tiers);
            return true;
        }

        void PapyrusAdd(std::monostate, RE::BSFixedString key, float amount)
        {
            const std::scoped_lock guard(lock);
            if (auto* f = Find(key.c_str())) AddTo(*f, amount);
        }

        float PapyrusGet(std::monostate, RE::BSFixedString key)
        {
            const std::scoped_lock guard(lock);
            const auto* f = Find(key.c_str());
            if (!f) return 0.0F;
            return f->def.model == Model::kTiers ? Value(*f) : Fame(*f) - Infamy(*f);
        }

        RE::BSFixedString PapyrusTitle(std::monostate, RE::BSFixedString key)
        {
            const std::scoped_lock guard(lock);
            const auto* f = Find(key.c_str());
            return f ? Title(*f) : "";
        }

        void OnAffinity(std::monostate, RE::BGSKeyword* keyword)
        {
            if (!keyword) return;
            const std::scoped_lock guard(lock);
            if (const auto found = affinity.find(keyword->GetFormID()); found != affinity.end()) ApplyAll(found->second);
        }

        // ---- C API ----

        std::uint32_t ApiCount()
        {
            const std::scoped_lock guard(lock);
            return static_cast<std::uint32_t>(factions.size());
        }

        std::int32_t ApiGet(std::uint32_t index, FusionReputationFaction* out)
        {
            const std::scoped_lock guard(lock);
            if (!out || out->size < sizeof(std::uint32_t) || index >= factions.size()) return 0;
            const auto& f = *factions[index];
            FusionReputationFaction full{};
            full.size = sizeof(full);
            full.key = f.key.c_str();
            full.name = f.def.name.c_str();
            full.group = f.def.group.c_str();
            full.icon = f.def.icon.c_str();
            full.model = f.def.model == Model::kTiers ? FUSIONREP_MODEL_TIERS : FUSIONREP_MODEL_FAME_INFAMY;
            full.title = Title(f);
            if (f.def.model == Model::kTiers) {
                full.value = Value(f);
                full.min = f.def.min;
                full.max = f.def.max;
                full.tierIndex = static_cast<std::int32_t>(TierIndex(f.def.tiers, full.value));
                full.tierCount = static_cast<std::int32_t>(f.def.tiers.size());
                const auto position = TierProgress(f.def.tiers, full.value);
                full.tierProgress = position.progress;
                full.tierRemaining = position.remaining;
                full.hidden = f.def.hidden && full.value == f.def.start;
            } else {
                full.fame = Fame(f);
                full.infamy = Infamy(f);
                full.maximum = Maximum(f);
                full.fameLevel = LevelOf(f, full.fame);
                full.infamyLevel = LevelOf(f, full.infamy);
                full.hidden = f.def.hidden && full.fame == 0.0F && full.infamy == 0.0F;
            }
            const auto bytes = std::min<std::size_t>(out->size, sizeof(full));
            std::memcpy(out, &full, bytes);
            out->size = static_cast<std::uint32_t>(bytes);
            return 1;
        }

        std::int32_t ApiFind(const char* key)
        {
            const std::scoped_lock guard(lock);
            const auto found = key ? byKey.find(key) : byKey.end();
            return found == byKey.end() ? -1 : static_cast<std::int32_t>(found->second);
        }

        std::int32_t ApiGetTier(std::uint32_t index, std::uint32_t tier, const char** label, float* at)
        {
            const std::scoped_lock guard(lock);
            if (index >= factions.size() || tier >= factions[index]->def.tiers.size()) return 0;
            const auto& entry = factions[index]->def.tiers[tier];
            if (label) *label = entry.label.c_str();
            if (at) *at = entry.at;
            return 1;
        }

        std::int32_t ApiKarma(float* out)
        {
            if (!out || !active) return 0;
            *out = Karma();
            return 1;
        }

        const char* ApiAlignment(float karma) { return Alignment(karma); }

        const char* ApiKarmaTitle()
        {
            auto* player = Player();
            return active && player ? KarmaTitle(karmaTitles, Karma(), player->GetLevel()) : "";
        }

        std::int32_t ApiNextChange(std::uint64_t after, FusionReputationChange* out)
        {
            const std::scoped_lock guard(changeLock);
            if (!out || out->size < sizeof(std::uint32_t)) return 0;
            for (const auto& change : changes) {
                if (change.sequence <= after) continue;
                const auto bytes = std::min<std::size_t>(out->size, sizeof(change));
                std::memcpy(out, &change, bytes);
                out->size = static_cast<std::uint32_t>(bytes);
                return 1;
            }
            return 0;
        }

        std::int32_t ApiAdd(const char* key, float amount)
        {
            const std::scoped_lock guard(lock);
            auto* f = key ? Find(key) : nullptr;
            if (f) AddTo(*f, amount);
            return f ? 1 : 0;
        }

        void ApiAddKarma(float amount) { RewardKarma({}, amount); }

        std::int32_t ApiRegisterTiers(const char* key, const char* name, const char* group, void* actorValue, float min, float max,
            const float* tierAt, const char* const* tierLabels, std::uint32_t tierCount)
        {
            if (!key || !name) return 0;
            std::vector<Tier> tiers;
            for (std::uint32_t i = 0; tierAt && tierLabels && i < tierCount; ++i) {
                if (!tierLabels[i] || (i > 0 && tierAt[i] <= tierAt[i - 1])) return 0;
                tiers.push_back({ tierAt[i], tierLabels[i] });
            }
            return RegisterTiers(key, name, group ? group : "", static_cast<RE::ActorValueInfo*>(actorValue), min, max, std::move(tiers)) ? 1 : 0;
        }

        const char* ApiGetDisplay(std::uint32_t index)
        {
            const std::scoped_lock guard(lock);
            return index < factions.size() ? factions[index]->def.display.c_str() : nullptr;
        }

        std::int32_t ApiTierAt(std::uint32_t index, float value, std::int32_t* tier, float* progress, float* remaining)
        {
            const std::scoped_lock guard(lock);
            if (index >= factions.size() || factions[index]->def.model != Model::kTiers) return 0;
            const auto position = TierProgress(factions[index]->def.tiers, value);
            if (tier) *tier = static_cast<std::int32_t>(position.tier);
            if (progress) *progress = position.progress;
            if (remaining) *remaining = position.remaining;
            return 1;
        }

        std::uint64_t ApiLastChange()
        {
            const std::scoped_lock guard(changeLock);
            return lastSequence;
        }

        constexpr FusionReputationAPI api{ sizeof(FusionReputationAPI), ApiCount, ApiGet, ApiFind, ApiGetTier, ApiKarma,
            ApiAlignment, ApiNextChange, ApiAdd, ApiAddKarma, ApiRegisterTiers, ApiGetDisplay, ApiTierAt, ApiLastChange, ApiKarmaTitle };

        constexpr std::uint32_t kValuesRecord = 'FKRV';
        // 2 adds the member factions this mod turned hostile.
        constexpr std::uint32_t kValuesVersion = 2;

        void WriteString(const F4SE::SerializationInterface* s, const std::string& text)
        {
            const auto length = static_cast<std::uint32_t>(text.size());
            s->WriteRecordData(&length, sizeof(length));
            s->WriteRecordData(text.data(), length);
        }

        bool ReadString(const F4SE::SerializationInterface* s, std::string& text)
        {
            std::uint32_t length{};
            if (s->ReadRecordData(&length, sizeof(length)) != sizeof(length) || length > 4096) return false;
            text.resize(length);
            return s->ReadRecordData(text.data(), length) == length;
        }
    }

    void Install()
    {
        const std::scoped_lock guard(lock);
        LoadCatalogs();
        ready = true;
        // A mod's API registration before kGameDataReady already added a faction.
        if (!factions.empty() || !questStages.empty() || !kills.empty() || !stats.empty() || !affinity.empty() || karmaValue) Activate();
    }

    void BeforeLoad()
    {
        const std::scoped_lock guard(lock);
        loading = true;
    }

    void ReconcileHostility()
    {
        const std::scoped_lock guard(lock);
        // At the main menu or mid-load there is no standing to read yet; Refresh reconciles after the load.
        auto* player = Player();
        if (!player || !player->GetParentCell() || loading) return;
        for (auto& f : factions) UpdateHostility(*f);
    }

    void Refresh()
    {
        const std::scoped_lock guard(lock);
        loading = false;
        if (!active) return;
        RegisterPlayerSink();
        killed.clear();
        lastStage = {};
        for (const auto& [id, value] : tracked)
            if (auto* form = RE::TESForm::GetFormByID<RE::ActorValueInfo>(id)) tracked[id] = Read(form);
        std::vector<float> mirrors;
        for (auto* mirror : karmaMirrors) mirrors.push_back(Read(mirror));
        SetKarma(AdoptKarma(Karma(), mirrors), false);
        for (auto& f : factions) {
            WriteDerived(*f);
            UpdateHostility(*f);
        }
        ResetBounties();
    }

    void Revert()
    {
        const std::scoped_lock guard(lock);
        savedKarma = 0.0F;
        pending.clear();
        for (auto& f : factions) {
            f->saved = { f->def.model == Model::kTiers ? f->def.start : 0.0F, 0.0F };
            f->hostile = false;
            f->madeHostile.clear();
        }
        const std::scoped_lock changesGuard(changeLock);
        changes.clear();
    }

    void Save(const F4SE::SerializationInterface* s)
    {
        const std::scoped_lock guard(lock);
        if (!active || !s->OpenRecord(kValuesRecord, kValuesVersion)) return;
        s->WriteRecordData(&savedKarma, sizeof(savedKarma));
        const auto count = static_cast<std::uint32_t>(factions.size() + pending.size());
        s->WriteRecordData(&count, sizeof(count));
        const auto write = [&](const std::string& key, const std::array<float, 2>& saved, bool hostile, const std::vector<RE::TESFaction*>& made) {
            WriteString(s, key);
            s->WriteRecordData(saved.data(), sizeof(saved));
            const std::uint8_t flag = hostile ? 1 : 0;
            s->WriteRecordData(&flag, sizeof(flag));
            const auto members = static_cast<std::uint32_t>(made.size());
            s->WriteRecordData(&members, sizeof(members));
            for (const auto* member : made) {
                const auto id = member->GetFormID();
                s->WriteRecordData(&id, sizeof(id));
            }
        };
        for (const auto& f : factions) write(f->key, f->saved, f->hostile, f->madeHostile);
        // Kept for a script that registers its faction later in the session; script factions have no members.
        for (const auto& [key, value] : pending) write(key, value.first, value.second, {});
    }

    bool Load(const F4SE::SerializationInterface* s, std::uint32_t type, std::uint32_t version, std::uint32_t)
    {
        if (type != kValuesRecord) return false;
        if (version != 1 && version != kValuesVersion) return true;
        const std::scoped_lock guard(lock);
        std::uint32_t count{};
        if (s->ReadRecordData(&savedKarma, sizeof(savedKarma)) != sizeof(savedKarma) || s->ReadRecordData(&count, sizeof(count)) != sizeof(count)) return true;
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string key;
            std::array<float, 2> saved{};
            std::uint8_t flag{};
            std::uint32_t members{};
            std::vector<RE::TESFaction*> made;
            bool ok = ReadString(s, key) && s->ReadRecordData(saved.data(), sizeof(saved)) == sizeof(saved) && s->ReadRecordData(&flag, sizeof(flag)) == sizeof(flag);
            if (ok && version >= 2) {
                ok = s->ReadRecordData(&members, sizeof(members)) == sizeof(members);
                for (std::uint32_t m = 0; ok && m < members; ++m) {
                    std::uint32_t id{};
                    ok = s->ReadRecordData(&id, sizeof(id)) == sizeof(id);
                    const auto resolved = ok ? s->ResolveFormID(id) : std::nullopt;
                    if (auto* member = resolved ? RE::TESForm::GetFormByID<RE::TESFaction>(*resolved) : nullptr) made.push_back(member);
                }
            }
            if (!ok) {
                spdlog::error("co-save: reputation record truncated after {} of {} factions", i, count);
                break;
            }
            // Version 1 kept no member list: as before, every member counts as flipped by this mod.
            const auto adopt = [&](Faction& f, std::vector<RE::TESFaction*> flipped) {
                if (flag == 0) return;
                f.hostile = true;
                for (auto* member : flipped)
                    if (std::ranges::find(f.madeHostile, member) == f.madeHostile.end()) f.madeHostile.push_back(member);
            };
            if (auto* f = Find(key)) {
                f->saved = saved;
                adopt(*f, version >= 2 ? std::move(made) : f->members);
            } else if (const auto by = replacedBy.find(key); by != replacedBy.end() && Find(by->second)) {
                // Hostility this mod set through the replaced faction is now the stand-in's to keep or undo.
                auto* standIn = Find(by->second);
                adopt(*standIn, standIn->members);
                pending[key] = { saved, false };
            } else {
                pending[key] = { saved, flag != 0 };
            }
        }
        return true;
    }

    bool RegisterNatives(RE::BSScript::IVirtualMachine* vm)
    {
        constexpr auto fnv = "FusionFramework:FameInfamy";
        vm->BindNativeMethod(fnv, "Add", FnvAdd, false, false);
        vm->BindNativeMethod(fnv, "AddExact", FnvAddExact, false, false);
        vm->BindNativeMethod(fnv, "Remove", FnvRemove, false, false);
        vm->BindNativeMethod(fnv, "RemoveExact", FnvRemoveExact, false, false);
        vm->BindNativeMethod(fnv, "Set", FnvSet, false, false);
        vm->BindNativeMethod(fnv, "Get", FnvGet, false, false);
        vm->BindNativeMethod(fnv, "GetPct", FnvGetPct, false, false);
        vm->BindNativeMethod(fnv, "GetThreshold", FnvGetThreshold, false, false);
        constexpr auto karma = "FusionFramework:Karma";
        vm->BindNativeMethod(karma, "Reward", RewardKarma, false, false);
        vm->BindNativeMethod(karma, "Get", GetKarma, false, false);
        vm->BindNativeMethod(karma, "KarmaActorValue", KarmaValue, false, false);
        constexpr auto main = "FusionFramework:Reputation";
        vm->BindNativeMethod(main, "GetKarma", GetKarma, false, false);
        vm->BindNativeMethod(main, "AddKarma", RewardKarma, false, false);
        vm->BindNativeMethod(main, "GetAlignment", GetAlignment, false, false);
        vm->BindNativeMethod(main, "KarmaActorValue", KarmaValue, false, false);
        vm->BindNativeMethod(main, "RegisterFaction", PapyrusRegister, false, false);
        vm->BindNativeMethod(main, "SetTiers", PapyrusSetTiers, false, false);
        vm->BindNativeMethod(main, "AddReputation", PapyrusAdd, false, false);
        vm->BindNativeMethod(main, "GetReputation", PapyrusGet, false, false);
        vm->BindNativeMethod(main, "GetTitle", PapyrusTitle, false, false);
        vm->BindNativeMethod(main, "OnAffinityEvent", OnAffinity, false, false);
        return true;
    }
}

extern "C" __declspec(dllexport) const FusionReputationAPI* FusionFramework_GetReputationAPI()
{
    return &fusionframework::reputation::registry::api;
}
