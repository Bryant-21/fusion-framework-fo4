#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/ShieldEquipment.h"
#include "fusionframework/tes/ShieldRules.h"
#include "Shields.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/Hooks.h"
#include "../GameIDs.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <format>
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
};
std::vector<Profile> profiles;
std::mutex queueLock;
std::unordered_set<std::uint32_t> pending;
std::unordered_set<std::uint32_t> reloadPending;
// Per actor: drawn state and the two hand items last queued. Update only reacts to a change in these (or a pending reload).
struct HandState {
    bool drawn;
    std::uint32_t right;
    std::uint32_t left;
    bool operator==(const HandState&) const = default;
};
std::unordered_map<std::uint32_t, HandState> lastQueued;
std::atomic_uint epoch{};
std::mutex traceLock;
std::unordered_map<std::uint32_t, std::uint32_t> traced;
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
// menu open) leaves it set, and the melee graphs start Melee_IdleLoc_SM in Block from iWantBlock (that flag) whenever it
// restarts: the player's shield went up on switches to first person (user, 2026-11-16).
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
    const bool oneHanded = OneHanded(Equipped(actor, 0).object);
    auto* shield = EquippedShield(actor);
    if (player) ClearStaleBlock(actor, shield && Converted(*shield));
    if (rules::EquipShield(player, actor.GetWeaponMagicDrawn(), oneHanded,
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

// Diagnostic for the Whiterun guards that keep redrawing (2026-11-16): an equip while drawn replays the draw, so every
// hand equip (not body armor) on an NPC that carries a converted shield is logged with its callers (module+RVA) and the
// actor's state.
using EquipFn = bool (*)(RE::ActorEquipManager*, RE::Actor*, const RE::BGSObjectInstance*, std::uint32_t, std::uint32_t,
    const RE::BGSEquipSlot*, bool, bool, bool, bool, bool);
EquipFn originalEquip{};

std::string Callers(void* const* frames, std::uint16_t count)
{
    std::string text;
    for (std::uint16_t i = 0; i < count; ++i) {
        HMODULE module{};
        char path[MAX_PATH]{};
        if (!::GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                static_cast<LPCSTR>(frames[i]), &module) || !::GetModuleFileNameA(module, path, MAX_PATH)) continue;
        const std::string_view name = path;
        text += std::format(" {}+{:#x}", name.substr(name.find_last_of("\\/") + 1),
            reinterpret_cast<std::uintptr_t>(frames[i]) - reinterpret_cast<std::uintptr_t>(module));
    }
    return text;
}

bool EquipObject(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::BGSObjectInstance* object, std::uint32_t stackID,
    std::uint32_t number, const RE::BGSEquipSlot* slot, bool queue, bool force, bool sounds, bool now, bool locked)
{
    const auto* armor = object && object->object ? object->object->As<RE::TESObjectARMO>() : nullptr;
    const bool traceable = actor && actor->currentProcess && actor != RE::PlayerCharacter::GetSingleton() && object &&
        object->object && (!armor || Converted(*armor)) && CarriesConvertedShield(*actor);
    if (!traceable) return originalEquip(manager, actor, object, stackID, number, slot, queue, force, sounds, now, locked);
    void* frames[8]{};
    const auto depth = ::RtlCaptureStackBackTrace(1, 8, frames, nullptr);
    const auto state = std::to_underlying(actor->weaponState);
    const auto* data = actor->currentProcess->middleHigh;
    const auto cull = data ? static_cast<std::uint8_t>(data->weaponCullCounter) : 0;
    const auto* right = Equipped(*actor, 0).object;
    const auto* left = Equipped(*actor, 1).object;
    const bool result = originalEquip(manager, actor, object, stackID, number, slot, queue, force, sounds, now, locked);
    std::uint32_t count{};
    {
        std::scoped_lock lock(traceLock);
        count = traced[actor->GetFormID()]++;
    }
    if (!rules::TraceEquip(count)) return result;
    const auto* item = object->object;
    spdlog::info("shield trace: {:08X} equip #{} {:08X} {} '{}' slot {:08X} queue {} force {} -> {}; weapon state {} combat {} "
        "cull {:#x} right {:08X} left {:08X}; from{}", actor->GetFormID(), count, item->GetFormID(), item->GetFormTypeString(),
        RE::TESFullName::GetFullName(*item), slot ? slot->GetFormID() : 0, queue, force, result, state, actor->IsInCombat(), cull,
        right ? right->GetFormID() : 0, left ? left->GetFormID() : 0, Callers(frames, depth));
    return result;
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
    for (auto* equipment : data->GetFormArray<RE::BGSKeyword>()) {
        if (!equipment || !equipment->formEditorID.c_str() || std::string_view(equipment->formEditorID.c_str()) != equipmentName) continue;
        for (auto* active : data->GetFormArray<RE::BGSKeyword>()) {
            if (active && active->GetFile(0) == equipment->GetFile(0) && active->formEditorID.c_str() &&
                std::string_view(active->formEditorID.c_str()) == activeName) {
                profiles.push_back({equipment, active});
                break;
            }
        }
    }
    if (!profiles.empty()) {
        fusionframework::actors::OnUpdate(Queue);
        if (!fusionframework::actors::Install()) spdlog::error("Weapon/shield actor update hook failed");
        const fusionframework::hooks::Hook trace{ RE::ID::ActorEquipManager::EquipObject, reinterpret_cast<void*>(&EquipObject),
            reinterpret_cast<void**>(&originalEquip) };
        fusionframework::hooks::Install(trace, "shield equip trace");
    }
    spdlog::info("Weapon/shield: {} converted equipment profiles; in-game validation pending", profiles.size());
}

void Reset()
{
    std::scoped_lock lock(queueLock);
    ++epoch;
    pending.clear();
    reloadPending.clear();
    lastQueued.clear();
    staleBlockSince = -1.0F;
    std::scoped_lock trace(traceLock);
    traced.clear();
}
}
