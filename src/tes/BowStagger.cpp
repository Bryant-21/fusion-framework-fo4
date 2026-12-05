#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/BowRules.h"
#include "../GameIDs.h"
#include "BowRuntime.h"
#include "../ActorUpdateInternal.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/Hooks.h"

#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>

// Moved from Northern Fables, ported there from the recovered B21_ConversionRuntime BowStagger: CalculateStagger reports
// "small" for a positive Skyrim magnitude and remembers the fractional value per HitData (kept across Copy and dropped on
// destroy); Actor::Stagger then feeds that value to AIProcess::SetStaggerMagnitude and the target graph's staggerMagnitude
// float, and the block AP drain scales by it.
namespace fusionframework::tes::bowstagger {
namespace {

namespace ids = fusionframework::ids::Bows;
using rules::StaggerSettings;

static_assert(offsetof(RE::HitData, weapon) == 0x58);
static_assert(offsetof(RE::HitData, stagger) == 0xAC);
static_assert(offsetof(RE::HitData, flags) == 0xC4);

using CalculateFn = std::int32_t (*)(RE::HitData*, RE::Actor*, RE::Actor*);
using CopyFn = void (*)(RE::HitData*, const RE::HitData*);
using DestroyFn = void (*)(RE::HitData*);
using ProcessFn = void (*)(RE::AIProcess*, float);
using VariableFn = bool (*)(RE::IAnimationGraphManagerHolder*, const RE::BSFixedString&, float);
using DrainFn = float (*)(const RE::HitData*);
CalculateFn originalCalculate{};
CopyFn originalCopy{};
DestroyFn originalDestroy{};
ProcessFn originalProcess{};
VariableFn originalVariable{};
DrainFn originalDrain{};

struct Weapon {
    std::uint8_t type{};
    float stagger{};
    const StaggerSettings* settings{};
};
struct Race {
    float mass = 1.0F;
    std::unordered_map<std::string, float> attacks;  // ATKD event -> source attack stagger
};

std::vector<std::unique_ptr<StaggerSettings>> profiles;
std::unordered_map<const RE::TESObjectWEAP*, Weapon> weapons;
std::unordered_map<const RE::TESRace*, Race> races;
std::unordered_map<const RE::TESObjectARMO*, float> armor;
std::mutex hitLock;
std::unordered_map<const void*, float> hitMagnitudes;
RE::Setting* blockStaggerMultiplier{};

struct Reaction {
    RE::Actor* actor;
    float magnitude;
};
thread_local const Reaction* reaction{};

void Store(const void* hit, std::optional<float> magnitude)
{
    std::scoped_lock lock(hitLock);
    if (magnitude) hitMagnitudes[hit] = *magnitude;
    else hitMagnitudes.erase(hit);
}

std::optional<float> Read(const void* hit)
{
    std::scoped_lock lock(hitLock);
    const auto found = hitMagnitudes.find(hit);
    return found == hitMagnitudes.end() ? std::nullopt : std::optional(found->second);
}

std::optional<float> BlockArmor(RE::Actor* actor, const StaggerSettings& source)
{
    using ShieldFn = RE::BGSObjectInstance* (*)(const RE::Actor*, RE::BGSObjectInstance*);
    static REL::Relocation<ShieldFn> shield{ RE::ID::Actor::GetCurrentShield };
    RE::BGSObjectInstance item{nullptr, nullptr};
    shield(actor, &item);
    if (item.object) {
        const auto found = armor.find(static_cast<RE::TESObjectARMO*>(item.object));
        return found == armor.end() ? std::nullopt : std::optional(found->second);
    }
    using IndexFn = std::uint32_t* (*)(const RE::Actor*, std::uint32_t*, const RE::BGSObjectInstance*);
    static REL::Relocation<IndexFn> indexOf{ ids::WeaponEquipIndex };
    RE::BGSObjectInstance empty{nullptr, nullptr};
    std::uint32_t index{};
    indexOf(actor, &index, &empty);
    actor->GetEquippedItem(&item, RE::BGSEquipIndex{index});
    if (!item.object || item.object->GetFormType() != RE::ENUM_FORM_ID::kWEAP) return 0.0F;
    const auto found = weapons.find(static_cast<RE::TESObjectWEAP*>(item.object));
    return found == weapons.end() ? std::nullopt : std::optional(rules::WeaponBlockArmor(source, found->second.type));
}

std::optional<float> SourceMagnitude(const RE::HitData* hit, RE::Actor* attacker, RE::Actor* target)
{
    if (!attacker || !target || !hit->weapon.object || hit->flags.any(RE::HitData::Flag::kPredictBaseDamage, RE::HitData::Flag::kBash)) return std::nullopt;
    const auto weapon = weapons.find(static_cast<RE::TESObjectWEAP*>(hit->weapon.object));
    const auto race = races.find(target->race);
    if (weapon == weapons.end() || race == races.end() || (weapon->second.type != 7 && weapon->second.type != 9)) return std::nullopt;
    using PredicateFn = bool (*)(const RE::Actor*);
    static REL::Relocation<PredicateFn> isBashing{ ids::IsBashing };
    static REL::Relocation<PredicateFn> isBlocking{ RE::ID::Actor::GetBlocking };
    if (isBashing(attacker)) return std::nullopt;
    // The recovered runtime required the attacker's race ATKD row. Attackers whose race is not a
    // converted source race (the player, FO4 NPCs) have no source attack data: use multiplier 1.
    float attackMultiplier = 1.0F;
    if (weapon->second.stagger != 0.0F) {
        if (const auto attackerRace = races.find(attacker->race); attackerRace != races.end()) {
            if (!hit->attackData) {
                attackMultiplier = 0.0F;
            } else {
                const auto attack = attackerRace->second.attacks.find(hit->attackData->event.c_str());
                if (attack == attackerRace->second.attacks.end()) return std::nullopt;
                attackMultiplier = attack->second;
            }
        }
    }
    const bool blocking = isBlocking(target) && (target->niFlags.flags & 0x80000000U) == 0;
    const auto blockArmor = blocking ? BlockArmor(target, *weapon->second.settings) : std::optional(0.0F);
    if (!blockArmor) return std::nullopt;
    auto* values = RE::ActorValue::GetSingleton();
    const float mass = race->second.mass + target->GetActorValue(*values->mass) - target->GetBaseActorValue(*values->mass);
    return rules::StaggerMagnitude(*weapon->second.settings, weapon->second.stagger, attackMultiplier,
        attacker->GetActorValue(*values->bowStaggerBonus), mass, target == RE::PlayerCharacter::GetSingleton(), blocking, *blockArmor,
        target->GetActorValue(*values->block));
}

std::int32_t CalculateHit(RE::HitData* hit, RE::Actor* attacker, RE::Actor* target)
{
    const auto native = originalCalculate(hit, attacker, target);
    const auto magnitude = SourceMagnitude(hit, attacker, target);
    Store(hit, magnitude);
    return magnitude ? (*magnitude > 0.0F ? 1 : 0) : native;
}

void Copy(RE::HitData* destination, const RE::HitData* source)
{
    originalCopy(destination, source);
    Store(destination, Read(source));
}

void Destroy(RE::HitData* hit)
{
    Store(hit, std::nullopt);
    originalDestroy(hit);
}

// Inside FusionFramework's Actor::Stagger, once every filter (B21_Vehicles' seated riders) let it run.
bool Stagger(actors::internal::StaggerFn originalStagger, RE::Actor* actor, std::int32_t magnitude, RE::BGSAction* action, const RE::HitData* hit)
{
    const auto source = hit && rules::UsesFractionalMagnitude(magnitude, static_cast<std::int32_t>(hit->stagger.get())) ? Read(hit) : std::nullopt;
    struct Scope {
        const Reaction* previous;
        ~Scope() { reaction = previous; }
    } scope{reaction};
    const Reaction current{actor, source.value_or(0.0F)};
    reaction = source ? &current : nullptr;
    return originalStagger(actor, magnitude, action, hit);
}

void SetMagnitude(RE::AIProcess* process, float magnitude)
{
    originalProcess(process, reaction && reaction->actor->currentProcess == process ? reaction->magnitude : magnitude);
}

bool SetVariable(RE::IAnimationGraphManagerHolder* holder, const RE::BSFixedString& name, float value)
{
    if (reaction && static_cast<RE::IAnimationGraphManagerHolder*>(reaction->actor) == holder && std::string_view(name.c_str()) == "staggerMagnitude")
        value = reaction->magnitude;
    return originalVariable(holder, name, value);
}

float Drain(const RE::HitData* hit)
{
    const float native = originalDrain(hit);
    if (static_cast<std::int32_t>(hit->stagger.get()) == 1)
        if (const auto magnitude = Read(hit)) return rules::BlockDrain(native, *magnitude, blockStaggerMultiplier->GetFloat());
    return native;
}

}  // namespace

void Load(const nlohmann::json& section, std::string_view file)
{
    using bows::Number;
    using bows::Resolve;
    const auto values = section.value("settings", nlohmann::json::object());
    const auto setting = [&](const char* name, float fallback) { return Number(values, name, fallback); };
    auto profile = std::make_unique<StaggerSettings>(StaggerSettings{ setting("fStaggerMassBase", 0.0F),
        setting("fStaggerMassMult", 1.0F), setting("fStaggerPlayerMassMult", 2.0F), setting("fStaggerMassOffsetBase", 3.0F),
        setting("fStaggerMassOffsetMult", 0.15F), setting("fStaggerBlockAttackShieldBase", 1.0F), setting("fStaggerBlockAttackShieldMult", -0.005F),
        setting("fStaggerBlockBase", 0.5F), setting("fStaggerBlockMult", 0.005F), setting("fStagger1WeapAR", 10.0F), setting("fStagger2WeapAR", 15.0F),
        setting("fStaggerBowAR", 5.0F), setting("fStaggerDaggerAR", 5.0F) });
    std::size_t skipped = 0;
    for (const auto& row : section.value("weapons", nlohmann::json::array())) {
        auto* weapon = Resolve<RE::TESObjectWEAP>(row.value("weapon", nlohmann::json{}));
        const int type = row.value("animation_type", -1);
        if (!weapon || type < 0 || type > 9) {
            ++skipped;
            continue;
        }
        weapons[weapon] = {static_cast<std::uint8_t>(type), Number(row, "stagger"), profile.get()};
    }
    for (const auto& row : section.value("armor", nlohmann::json::array()))
        if (auto* item = Resolve<RE::TESObjectARMO>(row.value("armor", nlohmann::json{}))) armor[item] = Number(row, "armor_rating");
        else ++skipped;
    for (const auto& row : section.value("races", nlohmann::json::array())) {
        auto* race = Resolve<RE::TESRace>(row.value("race", nlohmann::json{}));
        if (!race) {
            ++skipped;
            continue;
        }
        Race entry{Number(row, "mass", 1.0F), {}};
        for (const auto& attack : row.value("attacks", nlohmann::json::array()))
            if (attack.contains("event")) entry.attacks[attack.value("event", std::string{})] = Number(attack, "stagger");
        races[race] = std::move(entry);
    }
    profiles.push_back(std::move(profile));
    spdlog::info("Bow stagger {}: {} weapons, {} races, {} armors, {} unresolved rows skipped", file, weapons.size(), races.size(), armor.size(),
        skipped);
}

void Install()
{
    if (weapons.empty() || races.empty()) return;
    blockStaggerMultiplier = RE::GameSettingCollection::GetSingleton()->GetSetting("fActionPointsBlockStaggerMult");
    if (!blockStaggerMultiplier || blockStaggerMultiplier->GetType() != RE::Setting::SETTING_TYPE::kFloat) {
        spdlog::warn("Bow stagger: fActionPointsBlockStaggerMult missing; native FO4 stagger stays");
        return;
    }
    const fusionframework::hooks::Hook hooks[]{
        { ids::CalculateStagger, reinterpret_cast<void*>(&CalculateHit), reinterpret_cast<void**>(&originalCalculate) },
        { ids::HitCopy, reinterpret_cast<void*>(&Copy), reinterpret_cast<void**>(&originalCopy) },
        { ids::HitDestroy, reinterpret_cast<void*>(&Destroy), reinterpret_cast<void**>(&originalDestroy) },
        { ids::SetMagnitude, reinterpret_cast<void*>(&SetMagnitude), reinterpret_cast<void**>(&originalProcess) },
        { RE::ID::IAnimationGraphManagerHolder::SetGraphVariableFloat, reinterpret_cast<void*>(&SetVariable), reinterpret_cast<void**>(&originalVariable) },
        { ids::BlockDrain, reinterpret_cast<void*>(&Drain), reinterpret_cast<void**>(&originalDrain) },
    };
    if (!fusionframework::hooks::Install(hooks, "bow stagger")) return;
    actors::internal::SetStaggerAround(&Stagger);
    if (!actors::Install()) {
        actors::internal::SetStaggerAround(nullptr);
        spdlog::error("Bow stagger: Actor::Stagger hook failed; staggers keep FO4's magnitudes");
        return;
    }
    spdlog::info("Bow stagger: active for {} weapons, {} races", weapons.size(), races.size());
}

void Reset()
{
    std::scoped_lock lock(hitLock);
    hitMagnitudes.clear();
}

}  // namespace fusionframework::tes::bowstagger
