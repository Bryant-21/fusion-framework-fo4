#include "fusionframework/Game.h"
#include "fusionframework/Condition.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/ItemInstance.h"

#include "GameIDs.h"
#include "Ordered.h"

#include <array>
#include <cmath>
#include <atomic>
#include <mutex>
#include <span>

namespace fusionframework::condition {
void ForgetWornArmor();
const Rules* CurrentRules();
void NotifyBroke(const EquipmentSelection& item);
std::vector<RE::TESForm*> HitDamageTypes(const RE::HitData& hit);
float ArmorHitDamage(RE::Actor& wearer, float damage, std::span<RE::TESForm* const> damageTypes, const EquipmentSelection& armor);

namespace {
using itemrules::InstanceHealth;
using itemrules::IsEligibleEquipment;
using itemrules::SupportsWeaponCondition;

std::mutex installMutex;
detail::Ordered<EquipBlocker> blockers;
detail::Ordered<ArmorRatingModifier> ratingModifiers;
std::atomic<CombatScale> combatScale{};

float ScaleAt(float health)
{
    const auto scale = combatScale.load(std::memory_order_acquire);
    if (!scale) return 1.0F;
    const float value = scale(health);
    return std::isfinite(value) && value >= 0 ? value : 1.0F;
}

using EquipActor = void (*)(RE::Actor*, const RE::BGSObjectInstance&, RE::ObjectEquipParams&);
EquipActor originalEquip{};
using EquipObject = bool (*)(RE::ActorEquipManager*, RE::Actor*, const RE::BGSObjectInstance&, std::uint32_t, std::uint32_t,
    const RE::BGSEquipSlot*, bool, bool, bool, bool, bool);
EquipObject originalEquipObject{};

bool SelectedStackIsBroken(RE::Actor& actor, const RE::BGSObjectInstance& object, std::uint32_t stackID)
{
    auto* base = object.object ? object.object->As<RE::TESBoundObject>() : nullptr;
    if (!IsEligibleEquipment(base) || !actor.inventoryList)
        return false;
    RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
    for (auto& item : actor.inventoryList->data) {
        if (item.object != base) continue;
        const RE::BGSInventoryItem::Stack* firstMatch = nullptr;
        std::uint32_t index{};
        for (const auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
            const auto* extra = stack->extra ? stack->extra->GetByType<RE::ExtraInstanceData>() : nullptr;
            if ((extra ? extra->data.get() : nullptr) != object.instanceData.get()) continue;
            if (index == stackID) return !CanEquip(InstanceHealth(stack->extra.get()));
            if (!firstMatch) firstMatch = stack;
        }
        // The engine falls back to the first matching instance when the supplied stack ID is stale.
        return firstMatch && !CanEquip(InstanceHealth(firstMatch->extra.get()));
    }
    return false;
}

bool RefusesEquip(RE::Actor& actor, const RE::BGSObjectInstance& object, std::uint32_t stackID)
{
    RE::BGSObjectInstance item{object.object, object.instanceData.get()};
    // Most callers leave the instance out and name the stack, and the engine looks it up only after this.
    if (!item.instanceData)
        if (const auto selected = SelectEquipment(actor, object.object->As<RE::TESBoundObject>(), stackID))
            item.instanceData = selected->instance;
    bool blocked{};
    blockers.ForEach([&](EquipBlocker blocker) { blocked = blocked || blocker(actor, item); });
    if (blocked) return true;
    if (!Ready() || !SelectedStackIsBroken(actor, item, stackID)) return false;
    spdlog::info("condition: blocked equip of broken item {:08X} on actor {:08X}", object.object->formID, actor.formID);
    return true;
}

// By the time the engine calls Actor::EquipObject it has put the old weapon away and made the new one current, so a
// refusal there leaves the actor holding a weapon that works and cannot be seen.
bool GuardEquip(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::BGSObjectInstance& object, std::uint32_t stackID,
    std::uint32_t number, const RE::BGSEquipSlot* slot, bool queueEquip, bool forceEquip, bool playSounds, bool applyNow, bool locked)
{
    if (actor && object.object && RefusesEquip(*actor, object, stackID)) return false;
    return originalEquipObject(manager, actor, object, stackID, number, slot, queueEquip, forceEquip, playSounds, applyNow, locked);
}

void Equip(RE::Actor* actor, const RE::BGSObjectInstance& object, RE::ObjectEquipParams& parameters)
{
    originalEquip(actor, object, parameters);
    ForgetWornArmor();
    if (Ready() && actor && actor->IsPlayerRef()) NotifyChanged();
}

bool InstallEquipGuard()
{
    if (originalEquip) return true;
    const std::array<hooks::Hook, 2> hooks{ {
        { RE::ID::ActorEquipManager::EquipObject, reinterpret_cast<void*>(&GuardEquip), reinterpret_cast<void**>(&originalEquipObject) },
        { ids::Condition::ActorEquipObject, reinterpret_cast<void*>(&Equip), reinterpret_cast<void**>(&originalEquip) },
    } };
    if (!hooks::Install(hooks, "condition equip guard")) return false;
    spdlog::info("condition: equip guard installed on ActorEquipManager::EquipObject");
    return true;
}

using WeaponDamage = float (*)(const RE::TESForm*, const RE::TESObjectWEAP::InstanceData*, const RE::TESAmmo*, float, float);
using ArmorBonus = float (*)(float, const RE::TESObjectARMO*, const RE::TBO_InstanceData*);
WeaponDamage weaponDamage{};
ArmorBonus armorBonus{};

float CombatHealth(float health)
{
    const auto* rules = CurrentRules();
    return rules && rules->combatHealth ? rules->combatHealth(health) : health;
}

float CalculateWeaponDamage(const RE::TESForm* actor, const RE::TESObjectWEAP::InstanceData* weapon,
    const RE::TESAmmo* ammo, float health, float multiplier)
{
    float scale = 1.0F;
    if (weapon && !weapon->flags.any(RE::WEAPON_FLAGS::kBoundWeapon, RE::WEAPON_FLAGS::kEmbeddedWeapon,
            RE::WEAPON_FLAGS::kNotPlayable, RE::WEAPON_FLAGS::kNonHostile) &&
        SupportsWeaponCondition(*weapon->type, weapon->attackDamage)) {
        scale = ScaleAt(health);
        health = CombatHealth(health);
    }
    return weaponDamage(actor, weapon, ammo, health, multiplier) * scale;
}

float CalculateArmorBonus(float health, const RE::TESObjectARMO* armor, const RE::TBO_InstanceData* instance)
{
    float delta{};
    ratingModifiers.ForEach([&](ArmorRatingModifier modifier) { delta += modifier(armor, instance); });
    if (!IsEligibleEquipment(armor)) return armorBonus(health, armor, instance) + delta;
    const float bonus = armorBonus(CombatHealth(health), armor, instance) + delta;
    const float scale = ScaleAt(health);
    if (scale == 1.0F) return bonus;
    // The bonus adds to the item's own rating, so the scale's share of the whole rating goes on it.
    const auto rating = instance ? static_cast<const RE::TESObjectARMO::InstanceData*>(instance)->rating : armor->armorData.rating;
    if (rating > 0x7FFF) return bonus;  // an OMOD wrapped it below zero
    return bonus + (scale - 1.0F) * std::max(0.0F, static_cast<float>(rating) + bonus);
}

bool InstallCombatHooks()
{
    if (weaponDamage && armorBonus) return true;
    const std::array<hooks::Hook, 2> hooks{ {
        { RE::ID::CombatFormulas::CalcWeaponDamage, reinterpret_cast<void*>(&CalculateWeaponDamage), reinterpret_cast<void**>(&weaponDamage) },
        { ids::Condition::CalculateItemHealthArmorBonus, reinterpret_cast<void*>(&CalculateArmorBonus), reinterpret_cast<void**>(&armorBonus) },
    } };
    if (!hooks::Install(hooks, "condition combat")) return false;
    spdlog::info("condition: weapon damage and armor rating formulas installed");
    return true;
}

float GameSetting(const char* name, float shipped)
{
    auto* settings = RE::GameSettingCollection::GetSingleton();
    const auto* setting = settings ? settings->GetSetting(name) : nullptr;
    return setting ? setting->GetFloat() : shipped;
}

const RE::TESObjectARMO::InstanceData* ArmorData(const EquipmentSelection& selected)
{
    if (selected.instance) return static_cast<const RE::TESObjectARMO::InstanceData*>(selected.instance.get());
    const auto* armor = selected.object ? selected.object->As<RE::TESObjectARMO>() : nullptr;
    return armor ? &armor->armorData : nullptr;
}

using DamageLimb = void (*)(RE::Actor&, const RE::HitData&, RE::BGSBodyPart&);
using WriteHealth = void (*)(RE::BGSInventoryItem::SetHealthFunctor*, RE::TESBoundObject&, RE::BGSInventoryItem::Stack&);
DamageLimb damageLimb{};
WriteHealth writeHealth{};

struct PreparedHit {
    EquipmentSelection selected;
    PowerArmorLoss loss;
    float hitLoss{};
    bool consumed{};
};

struct NativeHit {
    RE::Actor& actor;
    std::vector<PreparedHit> prepared;
    std::optional<float> health;
    std::optional<EquipmentSelection> broke;
};
thread_local NativeHit* nativeHit{};

EquipmentSelection CaptureNativeStack(RE::Actor& actor, RE::TESBoundObject& object, RE::BGSInventoryItem::Stack& stack)
{
    EquipmentSelection selected;
    selected.owner = actor.GetHandle();
    selected.object = &object;
    selected.stack.reset(&stack);
    selected.count = stack.count;
    selected.health = InstanceHealth(stack.extra.get());
    if (stack.extra) {
        if (const auto* instance = stack.extra->GetByType<RE::ExtraInstanceData>()) selected.instance = instance->data;
        if (const auto* mods = stack.extra->GetByType<RE::BGSObjectInstanceExtra>(); mods && mods->values)
            for (const auto& mod : mods->GetIndexData()) if (!mod.disabled) selected.attachments.push_back(mod.objectID);
    }
    return selected;
}

void WriteNativeArmorHealth(RE::BGSInventoryItem::SetHealthFunctor* writer,
    RE::TESBoundObject& object, RE::BGSInventoryItem::Stack& stack)
{
    auto* context = nativeHit;
    if (!context || !stack.IsEquipped()) {
        writeHealth(writer, object, stack);
        return;
    }

    // The engine already owns the inventory lock and has selected/split this stack.
    // Capture only the borrowed callback stack; the public selection APIs relock.
    const auto selected = CaptureNativeStack(context->actor, object, stack);
    const auto found = std::find_if(context->prepared.begin(), context->prepared.end(), [&](const auto& prepared) {
        const auto& before = prepared.selected;
        return !prepared.consumed && before.object == &object && before.instance == selected.instance &&
            before.attachments == selected.attachments && before.health == selected.health &&
            selected.count > 0 && selected.count <= before.count;
    });
    const float originalHealth = writer->health;
    if (found != context->prepared.end()) {
        found->consumed = true;
        if (std::isfinite(originalHealth) && originalHealth >= 0 && originalHealth < selected.health)
            writer->health = PowerArmorHealth(selected.health, originalHealth, found->hitLoss, found->loss);
    }
    writeHealth(writer, object, stack);
    if (writer->health != originalHealth) context->health = InstanceHealth(stack.extra.get());
    if (found != context->prepared.end() && InstanceHealth(stack.extra.get()) <= 0) context->broke = found->selected;
    writer->health = originalHealth;
}

void DamageExternalLimb(RE::Actor& actor, const RE::HitData& hit, RE::BGSBodyPart& part)
{
    const auto* rules = CurrentRules();
    if (&actor != RE::PlayerCharacter::GetSingleton() || !Ready() || !rules || !rules->powerArmorLoss) {
        damageLimb(actor, hit, part);
        return;
    }
    NativeHit context{actor};
    if (actor.inventoryList) {
        RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
        for (auto& item : actor.inventoryList->data) {
            auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor || !IsEligibleEquipment(armor) || !armor->HasKeyword(RE::PowerArmor::GetArmorKeyword())) continue;
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
                if (!stack->IsEquipped()) continue;
                if (stack->count) context.prepared.push_back({CaptureNativeStack(actor, *armor, *stack)});
                break;
            }
        }
    }
    // Worn-keyword conditions may enumerate inventory. Resolve all conditions and
    // random rolls before entering the engine's locked damage transaction.
    const auto damageTypes = HitDamageTypes(hit);
    for (auto& prepared : context.prepared) {
        prepared.loss = rules->powerArmorLoss(prepared.selected);
        const auto* data = ArmorData(prepared.selected);
        if (data && data->health > 0)
            prepared.hitLoss = ArmorHitDamage(actor, hit.totalDamage, damageTypes, prepared.selected) / static_cast<float>(data->health);
    }
    auto* previous = std::exchange(nativeHit, &context);
    damageLimb(actor, hit, part);
    nativeHit = previous;

    // Native break/unequip reads ExtraHealth after the write, but its final limb
    // actor-value update uses the earlier local float. Synchronize that same AV.
    if (context.health && part.data.actorValue) actor.SetActorValue(*part.data.actorValue, *context.health * 100.0F);
    if (context.broke) F4SE::GetTaskInterface()->AddTask([item = std::move(*context.broke)] { NotifyBroke(item); });
}

bool InstallPowerArmor()
{
    if (damageLimb && writeHealth) return true;
    const auto limbTarget = REL::Relocation<std::uintptr_t>{ids::Condition::PowerArmorDamageExternalLimb}.address();
    const REL::Relocation<std::uintptr_t*> writerTable{RE::VTABLE::BGSInventoryItem__SetHealthFunctor[0]};
    const std::array<hooks::Hook, 2> hooks{{
        { limbTarget, reinterpret_cast<void*>(&DamageExternalLimb), reinterpret_cast<void**>(&damageLimb) },
        { writerTable.get()[0], reinterpret_cast<void*>(&WriteNativeArmorHealth), reinterpret_cast<void**>(&writeHealth) },
    }};
    if (!hooks::Install(hooks, "condition power armor")) return false;
    spdlog::info("condition: native power armor wear goes through the condition rules");
    return true;
}
}  // namespace

std::vector<RE::TESForm*> HitDamageTypes(const RE::HitData& hit)
{
    std::vector<RE::TESForm*> types;
    if (hit.damageTypes)
        for (const auto& typed : *hit.damageTypes) types.push_back(typed.first);
    return types;
}

float ArmorHitDamage(RE::Actor& wearer, float damage, std::span<RE::TESForm* const> damageTypes, const EquipmentSelection& armor)
{
    const auto* data = ArmorData(armor);
    const auto* values = RE::ActorValue::GetSingleton();
    if (!data || !values || !values->damageResistance) return 0;
    float resistance = static_cast<float>(data->rating) + wearer.GetActorValue(*values->damageResistance);
    if (data->damageTypes)
        for (const auto* type : damageTypes)
            for (const auto& resisted : *data->damageTypes)
                if (resisted.first == type) {
                    resistance += static_cast<float>(static_cast<std::int32_t>(resisted.second.i));
                    break;
                }
    constexpr LimbDamageSettings shipped;
    const LimbDamageSettings settings{
        .damageFactor = GameSetting("fPowerArmorLimbDamageFactor", shipped.damageFactor),
        .damageBase = GameSetting("fPowerArmorLimbDamageBase", shipped.damageBase),
        .armorFactor = GameSetting("fPowerArmorLimbArmorFactor", shipped.armorFactor),
        .armorBase = GameSetting("fPowerArmorLimbArmorBase", shipped.armorBase),
        .reductionExponent = GameSetting("fPowerArmorLimbArmorDmgReductionExp", shipped.reductionExponent),
        .minimumReduction = GameSetting("fPowerArmorLimbMinDamageReduction", shipped.minimumReduction),
        .maximumReduction = GameSetting("fPowerArmorLimbMaxDamageReduction", shipped.maximumReduction),
    };
    return LimbArmorDamage(damage, resistance, settings) * GameSetting("fPowerArmorPCArmorDamageMultiplier", 1.0F);
}

bool InstallRuleHooks()
{
    const std::scoped_lock lock(installMutex);
    return InstallEquipGuard() && InstallCombatHooks() && InstallPowerArmor();
}

bool AddEquipBlocker(EquipBlocker blocker)
{
    if (!blocker) return false;
    {
        const std::scoped_lock lock(installMutex);
        if (!InstallEquipGuard()) return false;
    }
    blockers.Add(0, blocker);
    return true;
}

bool SetCombatScale(CombatScale scale)
{
    if (scale) {
        const std::scoped_lock lock(installMutex);
        if (!InstallCombatHooks()) return false;
    }
    combatScale.store(scale, std::memory_order_release);
    return true;
}

bool AddArmorRatingModifier(ArmorRatingModifier modifier)
{
    if (!modifier) return false;
    {
        const std::scoped_lock lock(installMutex);
        if (!InstallCombatHooks()) return false;
    }
    ratingModifiers.Add(0, modifier);
    return true;
}
}  // namespace fusionframework::condition
