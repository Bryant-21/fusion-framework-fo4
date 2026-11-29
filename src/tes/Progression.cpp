#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/ProgressionAPI.h"
#include "fusionframework/tes/ProgressionRules.h"
#include "../GameIDs.h"
#include "Progression.h"
#include "fusionframework/CoSave.h"
#include "fusionframework/Hooks.h"

#include <array>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

// Shared Elder Scrolls progression (include/fusionframework/tes/ProgressionAPI.h). FO4 kept Skyrim's skill-usage call sites
// (magic casters and targets, cloaks, commanded actors, the stealth meter, sneak attacks, Game.AdvanceSkill) but
// stubbed PlayerCharacter::UseSkill (vtable 0x108, a nullsub on OG and AE): that slot is the native feed. Hits,
// locks, pickpocketing, barter and crafting come from FO4's own events. Level-ups set the player's level with
// PlayerCharacter::SetLevel; FO4's own experience is dropped while a ruleset is active.
namespace fusionframework::tes::progression {
namespace {
using AV = RE::ActorValueInfo;

struct Owner {
    std::string name;
    std::vector<AV*> skills;
    ProgressionRules rules;
};

struct SkillState {
    float experience{};
    std::uint32_t legendary{};
};

constexpr std::uint32_t kRecord = 'TPRG';
constexpr std::uint32_t kRecordVersion = 1;
constexpr std::size_t kRing = 16;
constexpr std::uint32_t kCurrencyFormID = 0x0F;  // Caps001 / Skyrim Gold001

std::recursive_mutex lock;
std::vector<std::unique_ptr<Owner>> owners;
std::unordered_map<RE::TESFormID, SkillState> skills;
float characterProgress{};
std::array<SkillIncrease, kRing> ring{};
std::atomic<std::uint64_t> increases{}, levels{};
bool installed{};
std::uint8_t lockLevel{};

using RewardFn = void (*)(RE::Actor*, float, bool, RE::TESObjectREFR*, RE::TESObjectREFR*);
using OpenLockFn = void (*)(RE::TESObjectREFR*);
RewardFn originalReward{};
OpenLockFn originalOpenLock{};

RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

const Owner* Active()
{
    for (const auto& owner : owners)
        if (owner->rules.active(owner->rules.context)) return owner.get();
    return nullptr;
}

std::uint32_t IndexOf(const Owner& owner, const AV* value)
{
    for (std::uint32_t i = 0; i < owner.skills.size(); ++i)
        if (owner.skills[i] == value) return i;
    return kNoSkill;
}

float Level(const AV& value)
{
    auto* player = Player();
    return player ? player->GetBaseActorValue(value) : 0.0F;
}

void SetLevel(std::uint16_t level)
{
    using func_t = void (*)(RE::PlayerCharacter*, std::uint16_t);
    static REL::Relocation<func_t> func{ids::Player::SetLevel};
    if (auto* player = Player()) func(player, level);
}

void AddCharacterProgress(const Owner& owner, float gained)
{
    auto* player = Player();
    if (!player) return;
    const auto& rules = owner.rules;
    const float level = player->GetLevel();
    const auto advance = rules::AddExperience(characterProgress, level, gained,
        [&](float at) { return rules.levelThreshold(rules.context, static_cast<std::int32_t>(at)); });
    characterProgress = advance.experience;
    for (std::uint32_t i = 1; i <= advance.levels; ++i) {
        const auto next = static_cast<std::int32_t>(level) + static_cast<std::int32_t>(i);
        SetLevel(static_cast<std::uint16_t>(next));
        ++levels;
        rules.onLevelUp(rules.context, next);
        spdlog::info("progression: level {}", next);
    }
}

void Increase(const Owner& owner, std::uint32_t skill, float newLevel)
{
    auto* value = owner.skills[skill];
    Player()->SetBaseActorValue(*value, newLevel);
    const auto sequence = increases.load();
    ring[sequence % kRing] = {skill, newLevel};
    increases = sequence + 1;
    // GetFormEditorID, not CommonLib's AVIF formEditorID member: that is the AE offset (0x88); OG keeps it at 0x68.
    const char* editorID = value->GetFormEditorID();
    spdlog::info("progression: {} -> {}", editorID ? editorID : "", newLevel);
    AddCharacterProgress(owner, owner.rules.onSkillIncrease(owner.rules.context, skill, newLevel));
}

void AddExperience(const Owner& owner, std::uint32_t skill, float experience)
{
    if (skill >= owner.skills.size() || !Player()) return;
    auto& state = skills[owner.skills[skill]->GetFormID()];
    const float level = Level(*owner.skills[skill]);
    const auto& rules = owner.rules;
    const auto advance = rules::AddExperience(state.experience, level, experience,
        [&](float at) { return rules.experienceToAdvance(rules.context, skill, at); });
    state.experience = advance.experience;
    for (std::uint32_t i = 1; i <= advance.levels; ++i) Increase(owner, skill, level + static_cast<float>(i));
}

void Use(SkillUse use)
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    if (!owner) return;
    std::uint32_t skill = use.skill;
    const float experience = owner->rules.useExperience(owner->rules.context, use, skill);
    if (experience > 0.0F) AddExperience(*owner, skill, experience);
}

void Queue(const SkillUse& use)
{
    if (const auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([use] { Use(use); });
}

// PlayerCharacter::UseSkill(skill, points, advanceObject): may run off the main thread (magic casters).
void UseSkill(RE::PlayerCharacter*, AV* value, float points, RE::TESForm* source)
{
    if (!value || !(points > 0.0F)) return;
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    if (!owner) return;
    if (const auto skill = IndexOf(*owner, value); skill != kNoSkill) Queue({sizeof(SkillUse), SkillUseKind::kNative, skill, points, source});
}

void Reward(RE::Actor* actor, float amount, bool direct, RE::TESObjectREFR* target, RE::TESObjectREFR* weapon)
{
    if (actor == Player()) {
        const std::scoped_lock guard(lock);
        if (Active()) return;
    }
    originalReward(actor, amount, direct, target, weapon);
}

void OpenLock(RE::TESObjectREFR* ref)
{
    const auto* data = ref ? ref->GetLock() : nullptr;
    lockLevel = data ? data->baseLevel : 0;
    originalOpenLock(ref);
}

float Value(const RE::TESForm* item, std::int32_t count)
{
    return item ? static_cast<float>(RE::TESValueForm::GetFormValue(item, nullptr)) * static_cast<float>(std::abs(count)) : 0.0F;
}

bool MenuOpen(const char* name)
{
    auto* ui = RE::UI::GetSingleton();
    return ui && ui->GetMenuOpen(name);
}

// ContainerMenuMode STEALING_FROM_CONTAINER (1.10.155 PDB): FO4's pickpocket mode on a living actor.
bool Stealing()
{
    constexpr std::uint32_t kStealingFromContainer = 1;
    auto* ui = RE::UI::GetSingleton();
    const auto menu = ui ? ui->GetMenu<RE::ContainerMenu>() : nullptr;
    return menu && menu->menuMode.underlying() == kStealingFromContainer;
}

class Sinks final :
    public RE::BSTEventSink<RE::TESHitEvent>,
    public RE::BSTEventSink<RE::LocksPicked::Event>,
    public RE::BSTEventSink<RE::TESContainerChangedEvent>,
    public RE::BSTEventSink<RE::ItemCrafted::Event>
{
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*) override
    {
        auto* player = Player();
        if (!player || !event.usesHitData) return RE::BSEventNotifyControl::kContinue;
        const auto& hit = event.hitData;
        const auto* weapon = hit.weapon.object;
        auto* target = event.target ? event.target->As<RE::Actor>() : nullptr;
        auto* cause = event.cause ? event.cause->As<RE::Actor>() : nullptr;
        if (cause == player && target && target != player && weapon)
            Use({sizeof(SkillUse), SkillUseKind::kWeaponHit, kNoSkill, hit.totalDamage, weapon, nullptr, target});
        else if (target == player && cause != player) {
            const bool blocked = hit.flags.any(RE::HitData::Flag::kBlocked);
            Use({sizeof(SkillUse), blocked ? SkillUseKind::kBlock : SkillUseKind::kArmorHit, kNoSkill, hit.totalDamage, weapon, nullptr, cause});
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::LocksPicked::Event&, RE::BSTEventSource<RE::LocksPicked::Event>*) override
    {
        Use({sizeof(SkillUse), SkillUseKind::kLockpick, kNoSkill, static_cast<float>(lockLevel)});
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
    {
        auto* player = Player();
        if (!player || event.baseObjectFormID == kCurrencyFormID) return RE::BSEventNotifyControl::kContinue;
        const auto playerID = player->GetFormID();
        if (event.newContainerFormID != playerID && event.oldContainerFormID != playerID) return RE::BSEventNotifyControl::kContinue;
        const auto* item = RE::TESForm::GetFormByID(event.baseObjectFormID);
        if (MenuOpen("BarterMenu")) {
            const auto kind = event.newContainerFormID == playerID ? SkillUseKind::kBarterBuy : SkillUseKind::kBarterSell;
            Use({sizeof(SkillUse), kind, kNoSkill, Value(item, event.itemCount), item});
        } else if (event.newContainerFormID == playerID && Stealing()) {
            auto* victim = RE::TESForm::GetFormByID<RE::Actor>(event.oldContainerFormID);
            if (victim && !victim->IsDead(false))
                Use({sizeof(SkillUse), SkillUseKind::kPickpocket, kNoSkill, Value(item, event.itemCount), item, nullptr, victim});
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl ProcessEvent(const RE::ItemCrafted::Event& event, RE::BSTEventSource<RE::ItemCrafted::Event>*) override
    {
        if (const auto* recipe = event.recipe) {
            const auto* created = recipe->GetCreatedItem();
            Use({sizeof(SkillUse), SkillUseKind::kCraft, kNoSkill, Value(created, std::max<std::int32_t>(1, recipe->data.numConstructed)), recipe, event.workbench});
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

bool InstallHooks()
{
    if (installed) return true;
    const fusionframework::hooks::Hook hooks[]{
        {RE::ID::Actor::RewardExperience, reinterpret_cast<void*>(&Reward), reinterpret_cast<void**>(&originalReward)},
        {RE::ID::LockpickingMenu::OpenLockpickingMenu, reinterpret_cast<void*>(&OpenLock), reinterpret_cast<void**>(&originalOpenLock)},
    };
    if (!fusionframework::hooks::Install(hooks, "Progression")) return false;
    REL::Relocation<std::uintptr_t> vtable{RE::VTABLE::PlayerCharacter[0]};
    vtable.write_vfunc(0x108, &UseSkill);
    static Sinks sinks;
    if (auto* source = RE::TESHitEvent::GetEventSource()) source->RegisterSink(&sinks);
    if (auto* source = RE::LocksPicked::GetEventSource()) source->RegisterSink(&sinks);
    if (auto* source = RE::TESContainerChangedEvent::GetEventSource()) source->RegisterSink(&sinks);
    RE::ItemCrafted::RegisterSink(&sinks);
    installed = true;
    spdlog::info("progression: hooks and event sinks installed");
    return true;
}

bool Valid(const ProgressionRules* rules)
{
    return rules && rules->size >= sizeof(ProgressionRules) && rules->active && rules->useExperience && rules->experienceToAdvance &&
           rules->onSkillIncrease && rules->levelThreshold && rules->onLevelUp;
}

bool RegisterRules(const char* name, const SkillDef* defs, std::uint32_t count, const ProgressionRules* rules)
{
    const std::scoped_lock guard(lock);
    if (!name || !*name || !defs || !count || !Valid(rules)) return false;
    for (const auto& owner : owners)
        if (owner->name == name) return false;
    auto owner = std::make_unique<Owner>(Owner{name, {}, *rules});
    for (std::uint32_t i = 0; i < count; ++i) {
        if (defs[i].size < sizeof(SkillDef) || !defs[i].value || IndexOf(*owner, defs[i].value) != kNoSkill) return false;
        owner->skills.push_back(defs[i].value);
    }
    if (!InstallHooks()) return false;
    spdlog::info("progression: {} registered {} skills", name, count);
    owners.push_back(std::move(owner));
    return true;
}

template <class F>
bool WithSkill(const AV* value, F&& f)
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    const auto skill = owner ? IndexOf(*owner, value) : kNoSkill;
    if (skill == kNoSkill || !Player()) return false;
    return f(*owner, skill);
}

bool ApiAddExperience(const AV* value, float experience)
{
    return WithSkill(value, [&](const Owner& owner, std::uint32_t skill) {
        AddExperience(owner, skill, experience);
        return true;
    });
}

bool IncrementSkill(const AV* value, std::uint32_t count)
{
    return WithSkill(value, [&](const Owner& owner, std::uint32_t skill) {
        const float level = Level(*owner.skills[skill]);
        for (std::uint32_t i = 1; i <= count; ++i) {
            if (!(owner.rules.experienceToAdvance(owner.rules.context, skill, level + static_cast<float>(i - 1)) > 0.0F)) break;
            Increase(owner, skill, level + static_cast<float>(i));
        }
        skills[value->GetFormID()].experience = 0.0F;
        return true;
    });
}

bool ReportUse(const SkillUse* use)
{
    if (!use || use->size < sizeof(SkillUse)) return false;
    Use(*use);
    return true;
}

bool MakeLegendary(const AV* value)
{
    return WithSkill(value, [&](const Owner& owner, std::uint32_t skill) {
        if (!owner.rules.onLegendary) return false;
        const float reset = owner.rules.onLegendary(owner.rules.context, skill, Level(*owner.skills[skill]));
        if (reset < 0.0F) return false;
        Player()->SetBaseActorValue(*owner.skills[skill], reset);
        auto& state = skills[value->GetFormID()];
        state.experience = 0.0F;
        ++state.legendary;
        const char* editorID = value->GetFormEditorID();
        spdlog::info("progression: {} legendary #{} (reset to {})", editorID ? editorID : "", state.legendary, reset);
        return true;
    });
}

bool AdvanceLevel(float consumed)
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    auto* player = Player();
    if (!owner || !player) return false;
    const auto next = player->GetLevel() + 1;
    characterProgress = std::max(0.0F, characterProgress - consumed);
    SetLevel(static_cast<std::uint16_t>(next));
    ++levels;
    owner->rules.onLevelUp(owner->rules.context, next);
    return true;
}

std::uint32_t SkillCount()
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    return owner ? static_cast<std::uint32_t>(owner->skills.size()) : 0;
}

bool ApiSkillProgress(std::uint32_t skill, SkillProgress* out)
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    if (!out || !owner || skill >= owner->skills.size() || !Player()) return false;
    const auto* value = owner->skills[skill];
    const auto found = skills.find(value->GetFormID());
    const auto state = found == skills.end() ? SkillState{} : found->second;
    *out = {sizeof(SkillProgress), Level(*value), state.experience, 0.0F, state.legendary};
    out->threshold = std::max(0.0F, owner->rules.experienceToAdvance(owner->rules.context, skill, out->level));
    return true;
}

bool ApiCharacterProgress(CharacterProgress* out)
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    auto* player = Player();
    if (!out || !owner || !player) return false;
    const std::int32_t level = player->GetLevel();
    *out = {sizeof(CharacterProgress), level, characterProgress, std::max(0.0F, owner->rules.levelThreshold(owner->rules.context, level))};
    return true;
}

std::uint64_t IncreaseSequence() { return increases; }

bool ApiIncrease(std::uint64_t sequence, SkillIncrease* out)
{
    const std::scoped_lock guard(lock);
    const auto latest = increases.load();
    if (!out || sequence >= latest || latest - sequence > kRing) return false;
    *out = ring[sequence % kRing];
    return true;
}

std::uint64_t LevelSequence() { return levels; }

const char* ActiveOwner()
{
    const std::scoped_lock guard(lock);
    const auto* owner = Active();
    return owner ? owner->name.c_str() : nullptr;
}

// ---- co-save ----

struct Row {
    RE::TESFormID formID;
    float experience;
    std::uint32_t legendary;
};

void Save(const F4SE::SerializationInterface* serialization)
{
    const std::scoped_lock guard(lock);
    std::vector<Row> rows;
    for (const auto& [formID, state] : skills) rows.push_back({formID, state.experience, state.legendary});
    const auto count = static_cast<std::uint32_t>(rows.size());
    if (!serialization->OpenRecord(kRecord, kRecordVersion) || !serialization->WriteRecordData(&characterProgress, sizeof(characterProgress)) ||
        !serialization->WriteRecordData(&count, sizeof(count)) || (count && !serialization->WriteRecordData(rows.data(), sizeof(Row) * count)))
        spdlog::error("progression: co-save write failed");
}

void Revert()
{
    const std::scoped_lock guard(lock);
    skills.clear();
    characterProgress = 0.0F;
}

bool Load(const F4SE::SerializationInterface* serialization, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kRecord) return false;
    const std::scoped_lock guard(lock);
    float progress{};
    std::uint32_t count{};
    const auto header = sizeof(progress) + sizeof(count);
    if (version != kRecordVersion || length < header || serialization->ReadRecordData(&progress, sizeof(progress)) != sizeof(progress) ||
        serialization->ReadRecordData(&count, sizeof(count)) != sizeof(count) || length != header + sizeof(Row) * count) {
        spdlog::error("progression: co-save record v{} ({} bytes) unreadable; progress reset", version, length);
        return true;
    }
    std::vector<Row> rows(count);
    if (count && serialization->ReadRecordData(rows.data(), sizeof(Row) * count) != sizeof(Row) * count) return true;
    characterProgress = progress;
    for (const auto& row : rows) {
        if (const auto formID = serialization->ResolveFormID(row.formID)) skills[*formID] = {row.experience, row.legendary};
    }
    return true;
}
}

fusionframework::cosave::Handler CoSave()
{
    return {Save, Load, Revert};
}

void Install()
{
    const std::scoped_lock guard(lock);
    if (owners.empty()) spdlog::info("progression: no ruleset registered");
}
}

extern "C" __declspec(dllexport) const fusionframework::tes::ProgressionAPI* FusionFramework_GetProgressionAPI()
{
    using namespace fusionframework::tes::progression;
    static const fusionframework::tes::ProgressionAPI api{sizeof(api), fusionframework::tes::kProgressionAbi, RegisterRules, ApiAddExperience, IncrementSkill, ReportUse,
        MakeLegendary, AdvanceLevel, SkillCount, ApiSkillProgress, ApiCharacterProgress, IncreaseSequence, ApiIncrease, LevelSequence, ActiveOwner};
    return &api;
}
