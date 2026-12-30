#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PerkSystem.h"

#include "FrameworkToml.h"
#include "GameIDs.h"
#include "PerkSystemRules.h"

#include "fusionui/FusionUI.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <array>
#include <atomic>
#include <cmath>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

namespace fusionframework::perksystem {
namespace {
using ConditionFunction = RE::SCRIPT_FUNCTION::ConditionFunction_t;
using PapyrusHasPerk = bool(RE::BSScript::IVirtualMachine*, std::uint32_t, RE::Actor*, RE::BGSPerk*);

constexpr std::uint32_t kRecord = 'FPKS';
constexpr std::uint32_t kRecordVersion = 1;
constexpr std::size_t kNone = SIZE_MAX;

struct Entry {
    System system;
    std::string id;
    Mode mode;
    std::vector<RE::BGSPerk*> grants;
};

struct Baseline {
    bool active{};
    std::int32_t perkPoints{};
    std::vector<std::pair<RE::BGSPerk*, std::uint8_t>> perks;
    std::vector<RE::BGSPerk*> granted;
    std::optional<Special> special;
};

// BGSQuestPerkEntry isn't in CommonLib; its slots, rank and type are the same in every runtime.
using ApplyEntry = void(void*, RE::Actor*);
constexpr std::size_t kEntryRank = 0x8;
constexpr std::size_t kEntryGetType = 4;
constexpr std::size_t kEntryApply = 11;
constexpr std::uint32_t kQuestStageEntry = 0;

std::mutex lock;
std::vector<Entry> systems;  // appended at kGameDataReady only, then read from any thread
std::unordered_set<const RE::BGSPerk*> kept;
Baseline baseline;
std::atomic<std::size_t> active{ kNone };
std::atomic<bool> owning{};
ConditionFunction* originalHasPerk{};
ConditionFunction* originalDialogueHasPerk{};
PapyrusHasPerk* originalPapyrusHasPerk{};
ApplyEntry* originalApplyQuestStage{};
std::mutex stagesLock;
std::unordered_set<const void*> stagesDone;

RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

const Entry* Find(std::string_view id)
{
    for (const auto& entry : systems)
        if (entry.id == id) return &entry;
    return nullptr;
}

bool Satisfied(const RE::TESObjectREFR* actor, const void* perk)
{
    const auto index = active.load(std::memory_order_acquire);
    if (!perk || index == kNone || !actor || actor != Player()) return false;
    const auto* satisfies = systems[index].system.satisfies;
    return satisfies && satisfies(*static_cast<const RE::BGSPerk*>(perk));
}

bool Answer(ConditionFunction* original, RE::ConditionCheckParams& data, void* perk, void* second, float& value)
{
    const bool result = original(data, perk, second, value);
    if (result && value == 0.0F && Satisfied(data.actionRef, perk)) value = 1.0F;
    return result;
}

bool HasPerkCondition(RE::ConditionCheckParams& data, void* perk, void* second, float& value)
{
    return Answer(originalHasPerk, data, perk, second, value);
}

bool DialogueHasPerkCondition(RE::ConditionCheckParams& data, void* perk, void* second, float& value)
{
    return Answer(originalDialogueHasPerk, data, perk, second, value);
}

bool PapyrusHasPerkHook(RE::BSScript::IVirtualMachine* vm, std::uint32_t stack, RE::Actor* actor, RE::BGSPerk* perk)
{
    return originalPapyrusHasPerk(vm, stack, actor, perk) || Satisfied(actor, perk);
}

bool Swap(std::string_view name, ConditionFunction* replacement, ConditionFunction*& original)
{
    auto* command = RE::SCRIPT_FUNCTION::LocateScriptCommand(name);
    if (!command || !command->conditionFunction) return false;
    original = command->conditionFunction;
    command->conditionFunction = replacement;
    return true;
}

void InstallAnswers()
{
    static bool installed{};
    if (std::exchange(installed, true)) return;
    const bool conditions = Swap("HasPerk", HasPerkCondition, originalHasPerk);
    const bool dialogue = Swap("DialogueHasPerk", DialogueHasPerkCondition, originalDialogueHasPerk);
    const bool papyrus = hooks::Install({ ids::PerkSystem::PapyrusActorHasPerk, reinterpret_cast<void*>(PapyrusHasPerkHook),
                                          reinterpret_cast<void**>(&originalPapyrusHasPerk) }, "perk system");
    spdlog::info("perk system: HasPerk answers installed (condition {}, dialogue {}, Papyrus {})", conditions, dialogue, papyrus);
}

bool Owns(RE::PlayerCharacter& player, RE::BGSPerk* perk) { return perk && player.GetPerkRank(perk) != 0; }

// FO4's perk chart lists every playable, non-hidden perk (converted games hide theirs), each with its nextPerk ranks.
void SetAside(RE::PlayerCharacter& player)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return;
    std::unordered_set<RE::BGSPerk*> seen;
    for (auto* root : data->GetFormArray<RE::BGSPerk>()) {
        if (!root || !root->data.playable || root->data.hidden || root->data.trait) continue;
        for (auto* perk = root; perk && seen.insert(perk).second; perk = perk->nextPerk)
            if (Owns(player, perk) && !kept.contains(perk)) baseline.perks.emplace_back(perk, player.GetPerkRank(perk));
    }
    for (const auto& [perk, rank] : baseline.perks) player.RemovePerk(perk);
    spdlog::info("perk system: {} Fallout 4 perks and {} perk points set aside", baseline.perks.size(), player.perkCount);
}

void ApplyQuestStage(void* entry, RE::Actor* actor)
{
    {
        const std::scoped_lock guard(stagesLock);
        if (actor == Player() && stagesDone.erase(entry)) return;
    }
    originalApplyQuestStage(entry, actor);
}

// The perk ran its quest stage when it was taken. Run again, a S.P.E.C.I.A.L. training perk would add another point.
void GiveBack(RE::PlayerCharacter& player, RE::BGSPerk& perk, std::uint8_t rank)
{
    for (auto* entry : perk.perkEntries) {
        // Taking a rank runs that rank's entries only.
        if (!entry || reinterpret_cast<const std::uint8_t*>(entry)[kEntryRank] + 1 != rank) continue;
        auto** table = *reinterpret_cast<void***>(entry);
        if (reinterpret_cast<std::uint32_t (*)(void*)>(table[kEntryGetType])(entry) != kQuestStageEntry) continue;
        if (!originalApplyQuestStage)
            originalApplyQuestStage = reinterpret_cast<ApplyEntry*>(
                REL::Relocation<std::uintptr_t>{ reinterpret_cast<std::uintptr_t>(table) }.write_vfunc(kEntryApply, &ApplyQuestStage));
        const std::scoped_lock guard(stagesLock);
        stagesDone.insert(entry);
    }
    player.AddPerk(&perk, rank);
}

void SetSpecial(RE::PlayerCharacter& player, const Special& special)
{
    const auto* av = RE::ActorValue::GetSingleton();
    if (!av) return;
    const std::array values{ av->strength, av->perception, av->endurance, av->charisma, av->intelligence, av->agility, av->luck };
    for (std::size_t i = 0; i < values.size(); ++i)
        if (values[i]) player.SetBaseActorValue(*values[i], special[i]);
}

void Restore(RE::PlayerCharacter& player)
{
    for (auto* perk : baseline.granted)
        if (Owns(player, perk)) player.RemovePerk(perk);
    for (const auto& [perk, rank] : baseline.perks)
        if (!Owns(player, perk)) GiveBack(player, *perk, rank);
    if (baseline.special) SetSpecial(player, *baseline.special);
    player.perkCount = static_cast<std::int8_t>(std::clamp<std::int32_t>(player.perkCount + baseline.perkPoints, 0, 127));
    spdlog::info("perk system: {} Fallout 4 perks and {} perk points given back", baseline.perks.size(), baseline.perkPoints);
    baseline = {};
}

void Grant(RE::PlayerCharacter& player, const std::vector<RE::BGSPerk*>& wanted)
{
    for (auto it = baseline.granted.begin(); it != baseline.granted.end();) {
        if (std::ranges::find(wanted, *it) != wanted.end()) { ++it; continue; }
        if (Owns(player, *it)) player.RemovePerk(*it);
        it = baseline.granted.erase(it);
    }
    for (auto* perk : wanted) {
        if (!perk || Owns(player, perk)) continue;
        player.AddPerk(perk, 1);
        baseline.granted.push_back(perk);
    }
}

void Apply()
{
    auto* player = Player();
    if (!player) return;
    const std::scoped_lock guard(lock);
    std::vector<Candidate> candidates;
    for (const auto& entry : systems)
        candidates.push_back({ !entry.system.belongs, entry.system.belongs && entry.system.belongs() });
    const auto pick = PickActive(candidates);
    const auto index = pick.value_or(kNone);
    const bool own = pick && systems[*pick].mode == Mode::kOwn;
    if (index != active.load()) spdlog::info("perk system: character system {}", pick ? systems[*pick].id : "Fallout 4");
    active.store(index, std::memory_order_release);
    owning.store(own, std::memory_order_release);
    if (!own) {
        if (baseline.active) Restore(*player);
        return;
    }
    if (!baseline.active) {
        SetAside(*player);
        baseline.active = true;
    }
    baseline.perkPoints += player->perkCount;
    player->perkCount = 0;
    Grant(*player, systems[index].grants);
}

class LevelSink final : public RE::BSTEventSink<RE::LevelIncrease::Event>
{
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::LevelIncrease::Event&, RE::BSTEventSource<RE::LevelIncrease::Event>*) override
    {
        Refresh();
        return RE::BSEventNotifyControl::kContinue;
    }
};

RE::BGSPerk* Resolve(const F4SE::SerializationInterface* serial, std::uint32_t saved)
{
    const auto id = serial->ResolveFormID(saved);
    auto* form = id ? RE::TESForm::GetFormByID(*id) : nullptr;
    return form ? form->As<RE::BGSPerk>() : nullptr;
}

namespace theme = fusionui::modern::theme;
namespace w = fusionui::modern::w;

class Page final : public fusionui::Client
{
public:
    void Draw(const fusionui::FrameContext&) override
    {
        ImGui::SetCursorPos({ theme::Px(24), theme::Px(20) });
        ImGui::BeginChild("frameworkPerkSystems", { -theme::Px(24), -theme::Px(16) });
        w::Title(fusionui::localization::Text("Perk Systems"));
        w::Muted(fusionui::localization::Text("Each converted game's progression for its own characters. Own: it replaces Fallout 4's perk chart (Fallout 4 perks and points are set aside and come back when you switch). Beside: both run. Fallout 4 only: Fallout 4's SPECIAL and perks; the game's own skill and perk checks read values derived from them. Applies on the next launch."));
        const auto shared = FrameworkToml().LoadShared();
        const auto& toml = *shared;
        for (const auto& entry : systems) {
            w::Heading(fusionui::localization::Text(entry.system.name));
            std::vector<const char*> labels;
            std::vector<std::string> translatedLabels;
            std::vector<Mode> modes;
            translatedLabels.reserve(3);
            labels.reserve(3);
            for (auto mode : { Mode::kOwn, Mode::kBeside, Mode::kFo4 }) {
                if (!(entry.system.modes & Bit(mode))) continue;
                translatedLabels.push_back(mode == Mode::kOwn ? fusionui::localization::Text("Own perk chart") :
                    mode == Mode::kBeside ? fusionui::localization::Text("Beside Fallout 4") : fusionui::localization::Text("Fallout 4 only"));
                labels.push_back(translatedLabels.back().c_str());
                modes.push_back(mode);
            }
            const auto configured = EffectiveMode(ParseMode(toml.GetString("PerkSystem", entry.id, "")), entry.system.modes,
                                                  entry.system.defaultMode);
            const auto at = std::ranges::find(modes, configured) - modes.begin();
            ImGui::PushID(entry.id.c_str());
            const int picked = w::Segmented("mode", labels, static_cast<int>(at));
            w::Tooltip(fusionui::localization::Text("Pick how characters from this game level up. Restart the game for this to work.").c_str());
            if (picked >= 0)
                FrameworkToml().Update([&](config::Document& d) { d.Set("PerkSystem", entry.id, std::string(ModeName(modes[picked]))); });
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
};
Page page;
}

bool Register(const System& system)
{
    if (!system.id || !system.name || !(system.modes & Bit(system.defaultMode))) return false;
    const std::scoped_lock guard(lock);
    if (Find(system.id)) return false;
    const auto toml = FrameworkToml().Load();
    const auto mode = EffectiveMode(ParseMode(toml.GetString("PerkSystem", system.id, "")), system.modes, system.defaultMode);
    systems.push_back({ system, system.id, mode, {} });
    InstallAnswers();
    static LevelSink levelSink;
    static bool sinking{};
    if (!std::exchange(sinking, true))
        if (auto* source = RE::LevelIncrease::GetEventSource()) source->RegisterSink(&levelSink);
    fusionui::Register(page, { .name = "FusionFrameworkPerkSystems", .settings = true, .settingsLabel = "Perk Systems",
                               .settingsIcon = fusionui::modern::icon::Star, .settingsCategory = "Fusion Setup" });
    spdlog::info("perk system: {} registered, mode {}", system.id, ModeName(mode));
    return true;
}

Mode ModeOf(const char* id)
{
    const auto* entry = id ? Find(id) : nullptr;
    return entry ? entry->mode : Mode::kBeside;
}

const char* Active()
{
    const auto index = active.load(std::memory_order_acquire);
    return index == kNone ? nullptr : systems[index].system.id;
}

bool IsActive(const char* id)
{
    const auto* current = Active();
    return current && id && std::string_view(current) == id;
}

const char* ChartOwner() { return owning.load(std::memory_order_acquire) ? Active() : nullptr; }

void SetGrants(const char* id, std::span<RE::BGSPerk* const> perks)
{
    {
        const std::scoped_lock guard(lock);
        for (auto& entry : systems)
            if (id && entry.id == id) entry.grants.assign(perks.begin(), perks.end());
    }
    Refresh();
}

void HoldSpecial(const Special* special)
{
    const std::scoped_lock guard(lock);
    baseline.special = special ? std::optional(*special) : std::nullopt;
}

void Keep(RE::BGSPerk* perk)
{
    const std::scoped_lock guard(lock);
    if (perk) kept.insert(perk);
}

std::uint8_t SetAsideRank(const RE::BGSPerk* perk)
{
    const std::scoped_lock guard(lock);
    for (const auto& [aside, rank] : baseline.perks)
        if (aside == perk) return rank;
    return 0;
}

void Refresh()
{
    if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask(Apply);
}

void Revert()
{
    const std::scoped_lock guard(lock, stagesLock);
    baseline = {};
    stagesDone.clear();
}

void Save(const F4SE::SerializationInterface* serial)
{
    const std::scoped_lock guard(lock);
    if (!baseline.active) return;
    const auto count = [](const auto& list) { return static_cast<std::uint32_t>(list.size()); };
    bool ok = serial->OpenRecord(kRecord, kRecordVersion) && serial->WriteRecordData(baseline.perkPoints) &&
              serial->WriteRecordData(count(baseline.perks));
    for (const auto& [perk, rank] : baseline.perks) ok = ok && serial->WriteRecordData(perk->GetFormID()) && serial->WriteRecordData(rank);
    ok = ok && serial->WriteRecordData(count(baseline.granted));
    for (auto* perk : baseline.granted) ok = ok && serial->WriteRecordData(perk->GetFormID());
    if (baseline.special) ok = ok && serial->WriteRecordData(*baseline.special);
    if (!ok) spdlog::error("perk system: co-save write failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t)
{
    if (type != kRecord) return false;
    const std::scoped_lock guard(lock);
    baseline = {};
    const auto read = [&](auto& value) { return serial->ReadRecordData(&value, sizeof(value)) == sizeof(value); };
    std::uint32_t perks{}, granted{};
    bool ok = version == kRecordVersion && read(baseline.perkPoints) && read(perks);
    for (std::uint32_t i = 0; ok && i < perks; ++i) {
        std::uint32_t id{};
        std::uint8_t rank{};
        ok = read(id) && read(rank);
        if (auto* perk = ok ? Resolve(serial, id) : nullptr) baseline.perks.emplace_back(perk, rank);
    }
    ok = ok && read(granted);
    for (std::uint32_t i = 0; ok && i < granted; ++i) {
        std::uint32_t id{};
        ok = read(id);
        if (auto* perk = ok ? Resolve(serial, id) : nullptr) baseline.granted.push_back(perk);
    }
    if (!ok) {
        spdlog::error("perk system: co-save record v{} unreadable; the Fallout 4 perks set aside are lost", version);
        baseline = {};
        return true;
    }
    // Older records end here.
    if (Special special{}; read(special) && std::ranges::all_of(special, [](float value) { return std::isfinite(value); }))
        baseline.special = special;
    baseline.active = true;
    return true;
}
}
