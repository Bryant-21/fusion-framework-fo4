#include "fusionframework/Game.h"
#include "fusionframework/Condition.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/ItemInstance.h"

#include "GameIDs.h"
#include "Ordered.h"

#include <array>
#include <atomic>
#include <mutex>

namespace fusionframework::condition {
void ForgetWornArmor();
const Rules* CurrentRules();

namespace {
using itemrules::InstanceHealth;
using itemrules::IsEligibleEquipment;
using itemrules::SupportsWeaponCondition;

std::mutex installMutex;
detail::Ordered<EquipBlocker> blockers;
detail::Ordered<ArmorRatingModifier> ratingModifiers;

// --- Actor::EquipObject ---------------------------------------------------------------------------------------------
using EquipActor = void (*)(RE::Actor*, const RE::BGSObjectInstance&, RE::ObjectEquipParams&);
EquipActor originalEquip{};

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
        // Actor::EquipObject falls back to the first matching instance when the supplied stack ID is stale.
        return firstMatch && !CanEquip(InstanceHealth(firstMatch->extra.get()));
    }
    return false;
}

void Equip(RE::Actor* actor, const RE::BGSObjectInstance& object, RE::ObjectEquipParams& parameters)
{
    bool blocked{};
    if (actor) blockers.ForEach([&](EquipBlocker blocker) { blocked = blocked || blocker(*actor, object); });
    if (blocked) return;
    if (Ready() && actor && SelectedStackIsBroken(*actor, object, parameters.stackID)) {
        spdlog::info("condition: blocked equip of broken item {:08X} on actor {:08X}", object.object->formID, actor->formID);
        return;
    }
    originalEquip(actor, object, parameters);
    ForgetWornArmor();
    if (Ready() && actor && actor->IsPlayerRef()) NotifyChanged();
}

bool InstallEquipGuard()
{
    if (originalEquip) return true;
    if (!hooks::Install({ids::Condition::ActorEquipObject, reinterpret_cast<void*>(&Equip), reinterpret_cast<void**>(&originalEquip)},
            "condition equip guard")) return false;
    spdlog::info("condition: equip guard installed on Actor::EquipObject");
    return true;
}

// --- weapon damage and armor rating ---------------------------------------------------------------------------------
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
    if (weapon && !weapon->flags.any(RE::WEAPON_FLAGS::kBoundWeapon, RE::WEAPON_FLAGS::kEmbeddedWeapon,
            RE::WEAPON_FLAGS::kNotPlayable, RE::WEAPON_FLAGS::kNonHostile) &&
        SupportsWeaponCondition(*weapon->type, weapon->attackDamage)) health = CombatHealth(health);
    return weaponDamage(actor, weapon, ammo, health, multiplier);
}

float CalculateArmorBonus(float health, const RE::TESObjectARMO* armor, const RE::TBO_InstanceData* instance)
{
    float delta{};
    ratingModifiers.ForEach([&](ArmorRatingModifier modifier) { delta += modifier(armor, instance); });
    return armorBonus(IsEligibleEquipment(armor) ? CombatHealth(health) : health, armor, instance) + delta;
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

// --- power armor ----------------------------------------------------------------------------------------------------
using DamageLimb = void (*)(RE::Actor&, const RE::HitData&, RE::BGSBodyPart&);
using WriteHealth = void (*)(RE::BGSInventoryItem::SetHealthFunctor*, RE::TESBoundObject&, RE::BGSInventoryItem::Stack&);
DamageLimb damageLimb{};
WriteHealth writeHealth{};

struct PreparedHit {
    EquipmentSelection selected;
    PowerArmorLoss loss;
    bool consumed{};
};

struct NativeHit {
    RE::Actor& actor;
    std::vector<PreparedHit> prepared;
    std::optional<float> health;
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
            writer->health = ApplyConditionLoss(selected.health, ScalePowerArmorLoss(selected.health - originalHealth, found->loss));
    }
    writeHealth(writer, object, stack);
    if (writer->health != originalHealth) context->health = InstanceHealth(stack.extra.get());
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
    for (auto& prepared : context.prepared) prepared.loss = rules->powerArmorLoss(prepared.selected);
    auto* previous = std::exchange(nativeHit, &context);
    damageLimb(actor, hit, part);
    nativeHit = previous;

    // Native break/unequip reads ExtraHealth after the write, but its final limb
    // actor-value update uses the earlier local float. Synchronize that same AV.
    if (context.health && part.data.actorValue) actor.SetActorValue(*part.data.actorValue, *context.health * 100.0F);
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
