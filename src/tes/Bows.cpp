#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/BowRules.h"
#include "fusionframework/tes/Bows.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "BowRuntime.h"
#include "HandCastingRuntime.h"
#include "fusionframework/AnimationBridgeAPI.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/PluginCatalog.h"
#include "fusionframework/Task.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <vector>

extern "C" const FusionAnimationBridgeAPI* FusionFramework_GetAnimationBridgeAPI();

namespace fusionframework::tes::bows {
namespace {

// Skyrim WEAP DNAM animation types.
constexpr std::uint8_t kBow = 7;
constexpr std::uint8_t kStaff = 8;
constexpr std::uint8_t kCrossbow = 9;

// Nock, draw and release of an NPC's shot. Converted bows have no times of their own and the engine fills in one frame. It
// then rates them at ten shots a second, so archers never draw their melee weapon up close, and back away to shoot again.
constexpr float kBowShotSeconds = 2.5F;

// Combat AI's rating of a bow, so that it stays below an axe, mace or sword of the same tier. A fighter whose bow rates
// higher backs out of every melee to shoot. He still shoots at a distance: a melee weapon out of reach counts a tenth.
// Not a longer kBowShotSeconds: the VATS camera stays that long on each shot.
constexpr float kBowRating = 0.4F;

struct Ammo {
    bool nonBolt{};
    float damage{};
};

// Written once at kGameDataReady, read-only afterwards (anim events read them off the main thread).
std::unordered_map<const RE::TESObjectWEAP*, WeaponInfo> weapons;
std::unordered_map<RE::TESAmmo*, Ammo> ammunition;

std::mutex releaseLock;
std::unordered_map<const RE::Actor*, std::chrono::steady_clock::time_point> lastRelease;
std::atomic_bool loaded{};
bool staffCasting{};  // [HandCasting] bEnabled and a cataloged staff; set at kGameDataReady

bool IsPlayer(const RE::Actor& actor)
{
    return &actor == RE::PlayerCharacter::GetSingleton();
}

RE::Actor* ResolveActor(const RE::ObjectRefHandle& handle)
{
    const auto ref = handle.get();
    return ref && ref->GetFormType() == RE::ENUM_FORM_ID::kACHR ? static_cast<RE::Actor*>(ref.get()) : nullptr;
}

const WeaponInfo* EquippedRanged(RE::Actor& actor, RE::BGSObjectInstance& instance)
{
    actor.GetEquippedItem(&instance, RE::BGSEquipIndex{0});
    const auto found = weapons.find(instance.object ? instance.object->As<RE::TESObjectWEAP>() : nullptr);
    if (found == weapons.end()) return nullptr;
    const auto type = found->second.animationType;
    return type == kBow || type == kCrossbow ? &found->second : nullptr;
}

const RE::TESObjectWEAP* EquippedStaff(RE::Actor& actor)
{
    RE::BGSObjectInstance instance{nullptr, nullptr};
    actor.GetEquippedItem(&instance, RE::BGSEquipIndex{0});
    const auto* weapon = instance.object ? instance.object->As<RE::TESObjectWEAP>() : nullptr;
    const auto found = weapons.find(weapon);
    return found != weapons.end() && found->second.animationType == kStaff ? weapon : nullptr;
}

bool FirstRelease(const RE::Actor& actor)
{
    const auto now = std::chrono::steady_clock::now();
    std::lock_guard lock(releaseLock);
    auto& last = lastRelease[&actor];
    if (now - last < std::chrono::milliseconds(150)) return false;
    last = now;
    return true;
}

// A converted creature's staff attack clip sends staffRelease at its Hit frame (Oblivion); FO4 has no handler for it.
void ReleaseStaff(RE::Actor& actor)
{
    if (!staffCasting || !EquippedStaff(actor) || !FirstRelease(actor)) return;
    F4SE::GetTaskInterface()->AddTask([handle = actor.GetHandle()] {
        auto* actor = ResolveActor(handle);
        const auto* staff = actor && !actor->IsDead(false) ? EquippedStaff(*actor) : nullptr;
        if (staff) hands::CastStaff(*actor, *staff);
    });
}

RE::TESObjectWEAP::InstanceData* WeaponData(const RE::BGSObjectInstance& item)
{
    return item.instanceData ? static_cast<RE::TESObjectWEAP::InstanceData*>(item.instanceData.get()) :
        &static_cast<RE::TESObjectWEAP*>(item.object)->weaponData;
}

std::vector<rules::AmmoCandidate> CarriedAmmo(RE::Actor& actor)
{
    std::vector<rules::AmmoCandidate> candidates;
    RE::BSAutoReadLock lock(actor.inventoryList->rwLock);
    for (const auto& entry : actor.inventoryList->data) {
        auto* object = entry.object ? entry.object->As<RE::TESAmmo>() : nullptr;
        const auto profile = ammunition.find(object);
        if (profile == ammunition.end()) continue;
        std::uint32_t count{};
        bool equipped{};
        for (auto* stack = entry.stackData.get(); stack; stack = stack->nextStack.get()) {
            count += stack->count;
            equipped |= stack->IsEquipped();
        }
        candidates.push_back({reinterpret_cast<std::uintptr_t>(object), count, profile->second.damage, profile->second.nonBolt, equipped});
    }
    return candidates;
}

// The weapon instance, the equipped AMMO and the
// process's current ammo must all name the chosen arrows: TESObjectWEAP::Fire launches the instance's
// projectile and Actor::UseAmmo consumes the current ammo.
bool Bind(RE::Actor& actor, const WeaponInfo& weapon, RE::BGSObjectInstance& item)
{
    auto* process = actor.currentProcess;
    if (!process || !process->middleHigh || !actor.inventoryList) return false;
    constexpr std::uint32_t index = 0;
    auto* current = actor.GetCurrentAmmo(RE::BGSEquipIndex{index});
    const bool godMode = IsPlayer(actor) && RE::PlayerCharacter::GetSingleton()->IsGodMode();
    auto candidates = CarriedAmmo(actor);
    if (const auto profile = ammunition.find(current); godMode && profile != ammunition.end())
        candidates.push_back({reinterpret_cast<std::uintptr_t>(current), 1, profile->second.damage, profile->second.nonBolt, true});
    const auto* selected = rules::SelectAmmo(candidates, weapon.animationType, reinterpret_cast<std::uintptr_t>(current));
    auto* chosen = selected ? reinterpret_cast<RE::TESAmmo*>(selected->identity) : nullptr;
    const auto* slot = actor.race && index < actor.race->equipSlotArray.size() ? actor.race->equipSlotArray[index].equipSlot : nullptr;
    if (!chosen) {
        if (current && slot) {
            RE::BGSObjectInstance oldAmmo{current, nullptr};
            RE::ActorEquipManager::GetSingleton()->UnequipObject(&actor, &oldAmmo, 1, slot, 0xFFFFFFFF, false, false, true, false, nullptr);
        }
        actor.SetCurrentAmmo(RE::BGSEquipIndex{index}, nullptr);
        actor.SetCurrentAmmoCount(RE::BGSEquipIndex{index}, 0);
        return false;
    }
    auto* previousInstanceAmmo = WeaponData(item)->ammo;
    bool rebound{};
    if (previousInstanceAmmo != chosen) {
        RE::BSTSmartPointer<RE::TBO_InstanceData> clone{ item.object->As<RE::TESObjectWEAP>()->CreateInstanceData(item.instanceData.get()) };
        if (!clone) return false;
        static_cast<RE::TESObjectWEAP::InstanceData*>(clone.get())->ammo = chosen;
        RE::BSAutoLock lock(process->middleHigh->equippedItemsLock);
        for (auto& entry : process->middleHigh->equippedItems) {
            if (entry.equipIndex.index == index && entry.item.object == item.object && entry.item.instanceData.get() == item.instanceData.get()) {
                entry.item.instanceData = clone;
                item.instanceData = clone;
                rebound = true;
                break;
            }
        }
        if (!rebound) return false;
    }
    if (current != chosen) {
        if (!slot) return false;
        RE::BGSObjectInstance ammoItem{chosen, nullptr};
        RE::ActorEquipManager::GetSingleton()->EquipObject(&actor, ammoItem, 0, 1, slot, false, false, true, false, false);
        if (actor.GetCurrentAmmo(RE::BGSEquipIndex{index}) != chosen) return false;
    }
    if (current != chosen || (rebound && previousInstanceAmmo)) {
        // The native actor virtual takes the equip index by value; CommonLib's BGSEquipIndex destructor changes that ABI.
        using ReloadFn = bool (*)(RE::Actor*, const RE::BGSObjectInstance*, std::uint32_t);
        (*reinterpret_cast<ReloadFn**>(&actor))[0xEF](&actor, &item, index);
        spdlog::debug("Bows: {:08X} bound {} {:08X}", actor.GetFormID(), weapon.animationType == kBow ? "arrows" : "bolts", chosen->GetFormID());
    }
    if (weapon.animationType == kBow) actor.SetCurrentAmmoCount(RE::BGSEquipIndex{index}, godMode ? std::max(selected->count, 1U) : selected->count);
    return true;
}

void Release(RE::Actor& actor)
{
    RE::BGSObjectInstance instance{nullptr, nullptr};
    const auto* weapon = EquippedRanged(actor, instance);
    if (!weapon || actor.IsDead(false)) return;
    if (!Bind(actor, *weapon, instance)) {
        spdlog::debug("Bows: {:08X} released with no compatible ammunition", actor.GetFormID());
        return;
    }
    auto* ammo = actor.GetCurrentAmmo(RE::BGSEquipIndex{0});
    using FireFn = void (*)(const RE::BGSObjectInstance&, RE::TESObjectREFR*, std::uint32_t, RE::TESAmmo*, RE::AlchemyItem*);
    static REL::Relocation<FireFn> fire{ RE::ID::TESObjectWEAP::Fire };
    fire(instance, &actor, 0, ammo, nullptr);
    // Bows have no FO4 reload in the converted graph: keep the loaded count at the stock left.
    if (weapon->animationType == kBow && ammo) actor.SetCurrentAmmoCount(RE::BGSEquipIndex{0}, actor.GetInventoryObjectCount(ammo));
}

// Whiterun guards carry Steel Arrows and an Imperial Bow that names Iron Arrows, so FO4's combat AI never had the bow.
using CompositeFn = bool (*)(void* inventory, const RE::BGSObjectInstance* weapon, RE::TESForm* ammo);
CompositeFn originalComposite{};

RE::NiPointer<RE::Actor> CombatActor(void* inventory)
{
    // CombatInventory+0 is its CombatController: attacker handle at +0x68, cached attacker at +0x178 (OG and AE AddRangedWeapon).
    const auto controller = *static_cast<const std::uintptr_t*>(inventory);
    if (!controller) return nullptr;
    if (auto* cached = *reinterpret_cast<RE::Actor* const*>(controller + 0x178)) return RE::NiPointer<RE::Actor>(cached);
    return reinterpret_cast<const RE::ActorHandle*>(controller + 0x68)->get();
}

bool AddCompositeItem(void* inventory, const RE::BGSObjectInstance* item, RE::TESForm* secondary)
{
    if (originalComposite(inventory, item, secondary)) return true;
    const auto* weapon = item && item->object ? item->object->As<RE::TESObjectWEAP>() : nullptr;
    auto* ammo = secondary ? secondary->As<RE::TESAmmo>() : nullptr;
    const auto found = weapons.find(weapon);
    if (!ammo || found == weapons.end()) return false;
    const auto type = found->second.animationType;
    const auto actor = CombatActor(inventory);
    if ((type != kBow && type != kCrossbow) || !actor || !actor->inventoryList) return false;
    const auto own = reinterpret_cast<std::uintptr_t>(WeaponData(*item)->ammo);
    if (!rules::PairsCombatAmmo(CarriedAmmo(*actor), type, own, reinterpret_cast<std::uintptr_t>(ammo))) return false;
    using RangedFn = bool (*)(void*, const RE::BGSObjectInstance*, RE::TESAmmo*);
    static REL::Relocation<RangedFn> addRanged{ fusionframework::ids::CombatInventory::AddRangedWeapon };
    const bool added = addRanged(inventory, item, ammo);
    spdlog::info("Bows: {:08X} combat inventory {} {:08X} with {:08X}", actor->GetFormID(), added ? "pairs" : "refused",
        weapon->GetFormID(), ammo->GetFormID());
    return added;
}

struct CombatItem {
    std::byte base[0x10];
    RE::BGSObjectInstance item;
};
static_assert(offsetof(CombatItem, item) == 0x10);
using ScoreFn = float (*)(const CombatItem*, void* controller);
ScoreFn originalScore{};

float RangedScore(const CombatItem* self, void* controller)
{
    const float score = originalScore(self, controller);
    const auto found = weapons.find(self->item.object ? self->item.object->As<RE::TESObjectWEAP>() : nullptr);
    return found != weapons.end() && found->second.animationType == kBow ? score * kBowRating : score;
}

void InstallCombatAmmo()
{
    if (std::ranges::none_of(weapons, [](const auto& entry) { return entry.second.animationType != kStaff; })) return;
    REL::Relocation<std::uintptr_t> ranged{ RE::VTABLE::CombatInventoryItemRanged[0] };
    // write_vfunc publishes the slot before it returns the original: combat AI can run in between.
    originalScore = reinterpret_cast<const ScoreFn*>(ranged.address())[9];
    ranged.write_vfunc(9, &RangedScore);
    const fusionframework::hooks::Hook hook{ fusionframework::ids::CombatInventory::AddCompositeItem,
        reinterpret_cast<void*>(&AddCompositeItem), reinterpret_cast<void**>(&originalComposite) };
    fusionframework::hooks::Install(hook, "bow combat ammo");
}

// arrowRelease and staffRelease reach FO4 through BSAnimationGraphManager::ProcessEvent (one vtable for every actor's graph
// manager) or, for graphless actors, through the animation bridge's clip events.
using Process = RE::BSEventNotifyControl (*)(RE::BSAnimationGraphManager*, const RE::BSAnimationGraphEvent&,
    RE::BSTEventSource<RE::BSAnimationGraphEvent>*);
Process original{};
std::shared_mutex watchedLock;
std::vector<RE::Actor*> watched;  // sorted

RE::Actor* Watched(std::uint64_t holder)
{
    std::shared_lock lock(watchedLock);
    const auto found = std::ranges::lower_bound(watched, holder, {}, [](RE::Actor* actor) { return reinterpret_cast<std::uint64_t>(actor); });
    return found != watched.end() && reinterpret_cast<std::uint64_t>(*found) == holder ? *found : nullptr;
}

RE::BSEventNotifyControl ProcessHook(RE::BSAnimationGraphManager* manager, const RE::BSAnimationGraphEvent& event,
    RE::BSTEventSource<RE::BSAnimationGraphEvent>* source)
{
    // Other BSAnimationGraphEvent producers store handle bits in holderID: only a watched actor's pointer is dereferenced.
    const std::string_view tag(event.tag.c_str());
    if (tag == "arrowRelease") {
        if (auto* actor = Watched(event.holderID)) Fire(*actor);
    } else if (tag == "staffRelease") {
        if (auto* actor = Watched(event.holderID)) ReleaseStaff(*actor);
    }
    return original(manager, event, source);
}

void InstallGraphHook()
{
    if (original) return;
    auto* player = RE::PlayerCharacter::GetSingleton();
    RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
    if (!player || !player->GetAnimationGraphManagerImpl(manager) || !manager) return;
    // Swap the slot, not a MinHook detour: Northern Fables and Tales patch the same slot and each chains through the value it read.
    auto* table = *reinterpret_cast<std::uintptr_t**>(manager.get());
    original = reinterpret_cast<Process>(table[1]);
    REL::WriteSafeData(reinterpret_cast<std::uintptr_t>(&table[1]), reinterpret_cast<std::uintptr_t>(&ProcessHook));
    spdlog::info("Bows: arrowRelease/staffRelease graph hook installed");
}

bool OnBridgeEvent(void* target, const char* tag, const char*, void*)
{
    if (!target || !tag) return false;
    if (std::string_view(tag) == "arrowRelease") Fire(*static_cast<RE::Actor*>(target));
    else if (std::string_view(tag) == "staffRelease") ReleaseStaff(*static_cast<RE::Actor*>(target));
    return false;
}

std::vector<RE::Actor*> LoadedActors()
{
    std::vector<RE::Actor*> actors;
    if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->Get3D()) actors.push_back(player);
    if (auto* lists = RE::ProcessLists::GetSingleton()) {
        for (const auto& handle : lists->highActorHandles) {
            auto actor = handle.get();
            if (actor && actor->Get3D() && !actor->IsDeleted()) actors.push_back(actor.get());
        }
    }
    return actors;
}

// Main thread, ~10 Hz.
void Tick()
{
    InstallGraphHook();
    auto actors = LoadedActors();
    for (auto* actor : actors) {
        RE::BGSObjectInstance instance{nullptr, nullptr};
        if (const auto* weapon = EquippedRanged(*actor, instance)) Bind(*actor, *weapon, instance);
    }
    {
        std::lock_guard lock(releaseLock);
        std::erase_if(lastRelease, [&](const auto& entry) { return std::ranges::find(actors, entry.first) == actors.end(); });
    }
    std::ranges::sort(actors);
    std::unique_lock lock(watchedLock);
    watched = std::move(actors);
}

}  // namespace

void Fire(RE::Actor& actor)
{
    RE::BGSObjectInstance instance{nullptr, nullptr};
    if (!EquippedRanged(actor, instance) || !FirstRelease(actor)) return;
    // FO4 has no handler for arrowRelease; fire on the main thread like WeaponFireHandler would.
    F4SE::GetTaskInterface()->AddTask([handle = actor.GetHandle()] {
        if (auto* actor = ResolveActor(handle)) Release(*actor);
    });
}

bool Cataloged()
{
    return !weapons.empty();
}

const WeaponInfo* Find(const RE::TESObjectWEAP* weapon)
{
    const auto found = weapons.find(weapon);
    return found == weapons.end() ? nullptr : &found->second;
}

bool Loaded(RE::Actor& actor, std::uint32_t equipIndex, std::uint8_t animationType)
{
    auto* ammo = actor.GetCurrentAmmo(RE::BGSEquipIndex{equipIndex});
    const auto found = ammunition.find(ammo);
    return found != ammunition.end() && found->second.nonBolt == (animationType == kBow) &&
        (actor.GetInventoryObjectCount(ammo) > 0 || (IsPlayer(actor) && RE::PlayerCharacter::GetSingleton()->IsGodMode()));
}

void Load()
{
    const auto settings = fusionframework::FrameworkToml().Load();
    const bool bows = settings.GetBool("Bows", "bEnabled", true);
    const bool staves = settings.GetBool("HandCasting", "bEnabled", true);
    if (!bows && !staves) return;
    const bool stagger = bows && settings.GetBool("Bows", "bStagger", true);
    for (const auto& document : catalog::LoadDocuments("FusionFramework", "Weapons")) try {
        const auto& json = document.json;
        // Oblivion's catalog uses the Skyrim animation types (bow 7, staff 8).
        const auto source = json.value("source_game", std::string{});
        if (json.value("version", 0) != 1 || (source != "skyrimse" && source != "oblivion")) {
            spdlog::warn("Weapons {}: unsupported version/source; skipped", document.plugin);
            continue;
        }
        std::size_t skipped = 0, dwarven = 0;
        for (const auto& row : json.value("weapons", nlohmann::json::array())) {
            const auto type = static_cast<std::uint8_t>(row.value("animation_type", 0));
            if (!bows && type != kStaff) continue;
            auto* weapon = Resolve<RE::TESObjectWEAP>(row.value("weapon", nlohmann::json{}));
            if (!weapon) {
                ++skipped;
                continue;
            }
            auto& entry = weapons[weapon];
            entry.animationType = type;
            entry.dwarven = row.value("dwarven_crossbow", false);
            dwarven += entry.dwarven;
            if (auto& data = weapon->weaponData; type == kBow && data.rangedData)
                data.attackSeconds = data.rangedData->fireSeconds = kBowShotSeconds;
            staffCasting |= staves && type == kStaff;
        }
        for (const auto& row : json.value("ammunition", nlohmann::json::array())) {
            if (!bows) break;
            auto* ammo = Resolve<RE::TESAmmo>(row.value("ammo", nlohmann::json{}));
            if (!ammo) {
                ++skipped;
                continue;
            }
            ammunition[ammo] = {row.value("non_bolt", false), Number(row, "damage")};
        }
        if (const auto section = json.find("bow_stagger"); stagger && section != json.end() && section->is_object())
            bowstagger::Load(*section, document.plugin);
        spdlog::info("Weapons {}: {} weapons ({} Dwarven crossbows), {} ammunition, {} unresolved rows skipped", document.plugin,
            weapons.size(), dwarven, ammunition.size(), skipped);
    } catch (const std::exception& error) {
        spdlog::warn("Weapons {}: {}; the rest of the catalog is skipped", document.plugin, error.what());
    }
    if (stagger) bowstagger::Install();
    if (weapons.empty()) return;
    InstallCombatAmmo();
    if (staffCasting) hands::Activate();
    if (const auto* bridge = FusionFramework_GetAnimationBridgeAPI(); !bridge->Subscribe(&OnBridgeEvent, nullptr))
        spdlog::warn("Bows: animation bridge subscription failed; bridged archers will not fire");
    fusionframework::task::Every(std::chrono::milliseconds(100), [] {
        auto* ui = RE::UI::GetSingleton();
        return loaded.load() && !(ui && ui->GameIsPaused());
    }, Tick);
}

void SetLoaded(bool value)
{
    loaded = value;
    if (value) bowstagger::Reset();
}

}  // namespace fusionframework::tes::bows
