#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/ShieldEquipment.h"
#include "fusionframework/tes/ShieldRules.h"
#include "Shields.h"
#include "fusionframework/ActorUpdate.h"

#include <atomic>
#include <mutex>
#include <unordered_set>
#include <vector>

namespace fusionframework::tes::shields {
namespace {
struct Profile {
    RE::BGSKeyword* equipment;
    RE::BGSKeyword* active;
};
std::vector<Profile> profiles;
std::mutex queueLock;
std::unordered_set<std::uint32_t> pending;
std::unordered_set<std::uint32_t> reloadPending;
std::atomic_uint epoch{};

RE::BGSObjectInstance Equipped(RE::Actor& actor, std::uint32_t index)
{
    RE::BGSObjectInstance item{nullptr, nullptr};
    if (actor.currentProcess) actor.GetEquippedItem(&item, RE::BGSEquipIndex{index});
    return item;
}

bool OneHanded(const RE::TESForm* form)
{
    const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
    return weapon && weapon->IsOneHandedWeapon();
}

bool Converted(const RE::TESObjectARMO& armor)
{
    for (const auto& profile : profiles) if (armor.HasKeyword(profile.equipment)) return true;
    return false;
}

void Equip(RE::Actor& actor)
{
    RE::TESObjectARMO* best{};
    std::uint32_t bestStack{};
    if (!actor.inventoryList) return;
    {
        RE::BSAutoLock<RE::BSReadWriteLock, RE::BSAutoLockReadLockPolicy> lock(actor.inventoryList->rwLock);
        for (const auto& item : actor.inventoryList->data) {
            auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor || !Converted(*armor)) continue;
            std::uint32_t index{};
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                if (stack->IsEquipped()) return;
                if (stack->GetCount() > 0 && (!best || armor->armorData.rating > best->armorData.rating)) {
                    best = armor;
                    bestStack = index;
                }
            }
        }
    }
    if (best) RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, {best, nullptr}, bestStack, 1, nullptr,
        false, false, true, true, false);
}

void Update(RE::Actor& actor)
{
    if (!actor.currentProcess || !actor.Get3D()) return;
    const bool oneHanded = OneHanded(Equipped(actor, 0).object);
    auto* shield = EquippedShield(actor);
    if (rules::EquipShield(&actor == RE::PlayerCharacter::GetSingleton(), actor.GetWeaponMagicDrawn(), oneHanded,
        Equipped(actor, 1).object != nullptr, shield != nullptr)) {
        Equip(actor);
        shield = EquippedShield(actor);
    }
    bool changed = false;
    for (const auto& profile : profiles) {
        const bool active = oneHanded && shield && shield->HasKeyword(profile.equipment);
        if (active == actor.HasKeywordHelper(profile.active, nullptr)) continue;
        if (active) actor.AddKeyword(profile.active);
        else actor.RemoveKeyword(profile.active);
        changed = true;
    }
    const auto id = actor.GetFormID();
    if (changed) reloadPending.insert(id);
    if (reloadPending.contains(id) && actor.currentProcess->RequestLoadAnimationsForWeaponChange(actor)) reloadPending.erase(id);
}

void Queue(RE::Actor* actor, float)
{
    if (!actor || !actor->currentProcess || !actor->Get3D()) return;
    const auto id = actor->GetFormID();
    std::scoped_lock lock(queueLock);
    if (!pending.insert(id).second) return;
    const auto generation = epoch.load();
    F4SE::GetTaskInterface()->AddTask([handle = actor->GetHandle(), id, generation] {
        {
            std::scoped_lock lock(queueLock);
            if (epoch.load() != generation) return;
            pending.erase(id);
        }
        const auto ref = handle.get();
        if (auto* actor = ref ? ref->As<RE::Actor>() : nullptr) Update(*actor);
    });
}
}

void Load()
{
    auto* data = RE::TESDataHandler::GetSingleton();
    constexpr std::string_view equipmentName = "B21_TES_ShieldEquipment";
    constexpr std::string_view activeName = "B21_TES_WeaponShieldActive";
    for (auto* equipment : data->GetFormArray<RE::BGSKeyword>()) {
        if (!equipment || std::string_view(equipment->formEditorID.c_str()) != equipmentName) continue;
        for (auto* active : data->GetFormArray<RE::BGSKeyword>()) {
            if (active && active->GetFile(0) == equipment->GetFile(0) && std::string_view(active->formEditorID.c_str()) == activeName) {
                profiles.push_back({equipment, active});
                break;
            }
        }
    }
    if (!profiles.empty()) {
        fusionframework::actors::OnUpdate(Queue);
        if (!fusionframework::actors::Install()) spdlog::error("Weapon/shield actor update hook failed");
    }
    spdlog::info("Weapon/shield: {} converted equipment profiles; in-game validation pending", profiles.size());
}

void Reset()
{
    std::scoped_lock lock(queueLock);
    ++epoch;
    pending.clear();
    reloadPending.clear();
}
}
