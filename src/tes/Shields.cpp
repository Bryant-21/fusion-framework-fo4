#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/ShieldEquipment.h"
#include "fusionframework/tes/ShieldRules.h"
#include "Shields.h"
#include "fusionframework/ActorUpdate.h"
#include "../GameIDs.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionframework::tes::shields {
namespace {
struct Profile {
    RE::BGSKeyword* equipment;
    RE::BGSKeyword* active;
    RE::BGSKeyword* bare;  // null in a conversion made before the shield had animations beside a spell or a bare hand
};
std::vector<Profile> profiles;
std::mutex queueLock;
std::unordered_set<std::uint32_t> pending;
std::unordered_set<std::uint32_t> reloadPending;
struct HandState {
    bool drawn;
    std::uint32_t right;
    std::uint32_t left;
    bool operator==(const HandState&) const = default;
};
std::unordered_map<std::uint32_t, HandState> lastQueued;
std::atomic_uint epoch{};
float staleBlockSince = -1.0F;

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

// Fists are a weapon to the engine; a spell in the hand is not.
bool NoWeapon(const RE::Actor& actor, const RE::TESForm* form)
{
    const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
    return !weapon || (actor.race && weapon == actor.race->unarmedWeapon);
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

// FO4 kept Skyrim's block bookkeeping (ActorStateManager::SetStatesAfterAction): blockStart sets wantBlocking only for an
// actor holding a shield, and only an accepted blockStop clears it. A release the graph refuses (mid-bash, staggered, a
// menu open) leaves it set. The melee graphs start Melee_IdleLoc_SM in Block from iWantBlock (that flag) whenever it
// restarts, so the player's shield goes up on switches to first person.
void ClearStaleBlock(RE::Actor& player, bool shielded)
{
    using BlockingFn = bool (*)(const RE::Actor*);
    static REL::Relocation<BlockingFn> blocking{ RE::ID::Actor::GetBlocking };
    static const auto start = std::chrono::steady_clock::now();
    const auto now = std::chrono::duration<float>(std::chrono::steady_clock::now() - start).count();
    if (!rules::StaleBlock(staleBlockSince, shielded && player.wantBlocking, blocking(&player), now, 0.5F)) return;
    player.wantBlocking = false;
    staleBlockSince = -1.0F;
    spdlog::info("Weapon/shield: player's block flag outlived the block (blockStop refused); cleared");
}

void Update(RE::Actor& actor)
{
    if (!actor.currentProcess || !actor.Get3D()) return;
    const bool player = &actor == RE::PlayerCharacter::GetSingleton();
    const auto* right = Equipped(actor, 0).object;
    const bool oneHanded = OneHanded(right);
    auto* shield = EquippedShield(actor);
    if (player) ClearStaleBlock(actor, shield && Converted(*shield));
    if (rules::EquipShield(player, actor.GetWeaponMagicDrawn(), oneHanded,
        Equipped(actor, 1).object != nullptr, shield != nullptr)) {
        Equip(actor);
        shield = EquippedShield(actor);
    }
    bool changed = false;
    const auto mark = [&](RE::BGSKeyword* keyword, bool on) {
        // Not HasKeywordHelper: it reads the base form and never sees what AddKeyword put on the actor.
        if (!keyword || on == actor.HasKeyword(keyword)) return;
        if (on) actor.AddKeyword(keyword);
        else actor.RemoveKeyword(keyword);
        changed = true;
    };
    for (const auto& profile : profiles) {
        const bool held = shield && shield->HasKeyword(profile.equipment);
        mark(profile.active, held && oneHanded);
        mark(profile.bare, held && NoWeapon(actor, right));
    }
    const auto id = actor.GetFormID();
    {
        std::scoped_lock lock(queueLock);
        if (changed) reloadPending.insert(id);
        if (!reloadPending.contains(id)) return;
    }
    if (actor.currentProcess->RequestLoadAnimationsForWeaponChange(actor)) {
        std::scoped_lock lock(queueLock);
        reloadPending.erase(id);
    }
}

void Queue(RE::Actor* actor, float)
{
    if (!actor || !actor->currentProcess || !actor->Get3D()) return;
    const auto id = actor->GetFormID();
    const auto* right = Equipped(*actor, 0).object;
    const auto* left = Equipped(*actor, 1).object;
    const HandState state{ actor->GetWeaponMagicDrawn(), right ? right->GetFormID() : 0, left ? left->GetFormID() : 0 };
    const bool player = actor == RE::PlayerCharacter::GetSingleton();
    std::scoped_lock lock(queueLock);
    const auto seen = lastQueued.find(id);
    if (!player && seen != lastQueued.end() && seen->second == state && !reloadPending.contains(id)) return;
    if (!pending.insert(id).second) return;
    lastQueued[id] = state;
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
    constexpr std::string_view bareName = "B21_TES_BareShieldActive";
    for (auto* equipment : data->GetFormArray<RE::BGSKeyword>()) {
        if (!equipment || !equipment->formEditorID.c_str() || std::string_view(equipment->formEditorID.c_str()) != equipmentName) continue;
        Profile profile{equipment, nullptr, nullptr};
        for (auto* keyword : data->GetFormArray<RE::BGSKeyword>()) {
            if (!keyword || keyword->GetFile(0) != equipment->GetFile(0) || !keyword->formEditorID.c_str()) continue;
            const std::string_view name(keyword->formEditorID.c_str());
            if (name == activeName) profile.active = keyword;
            if (name == bareName) profile.bare = keyword;
        }
        if (profile.active) profiles.push_back(profile);
    }
    if (!profiles.empty()) {
        fusionframework::actors::OnUpdate(Queue);
        if (!fusionframework::actors::Install()) spdlog::error("Weapon/shield actor update hook failed");
    }
    spdlog::info("Weapon/shield: {} converted equipment profiles", profiles.size());
}

void Reset()
{
    std::scoped_lock lock(queueLock);
    ++epoch;
    pending.clear();
    reloadPending.clear();
    lastQueued.clear();
    staleBlockSince = -1.0F;
}
}
