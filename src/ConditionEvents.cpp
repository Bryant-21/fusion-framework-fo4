#include "fusionframework/Game.h"
#include "fusionframework/Condition.h"
#include "fusionframework/Explosions.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/ItemInstance.h"
#include "fusionframework/LeftHand.h"
#include "fusionframework/Rolls.h"
#include "fusionframework/Task.h"
#include "fusionframework/WeaponTypes.h"

#include "GameIDs.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <deque>
#include <memory>
#include <mutex>
#include <random>
#include <span>

namespace fusionframework::condition {
bool InstallRuleHooks();
void NotifyBroke(const EquipmentSelection& item);
// The damage types a hit deals, and the durability points it costs the player's `armor`.
std::vector<RE::TESForm*> HitDamageTypes(const RE::HitData& hit);
float ArmorHitDamage(RE::Actor& wearer, float damage, std::span<RE::TESForm* const> damageTypes, const EquipmentSelection& armor);

namespace {
using itemrules::IsBashHit;
using itemrules::IsEligibleEquipment;
using itemrules::WearsWhenFired;

constexpr std::uint32_t kEnemyConditionSaveTag = 0x434E5043;
constexpr std::uint32_t saveVersion = 1;
std::atomic<const Rules*> rules{};
std::atomic_bool rulesReady{};
std::atomic<ArmorWear> armorWear{};
std::atomic<BreakListener> breakListener{};
std::mutex listenerMutex;
std::vector<Listeners> listeners;

template <class Call> void EachListener(Call&& call)
{
    std::vector<Listeners> copy;
    {
        std::lock_guard lock(listenerMutex);
        copy = listeners;
    }
    for (const auto& listener : copy) call(listener);
}

void NotifyWeaponFired(std::uint64_t token, const Projectiles& projectiles)
{
    EachListener([&](const Listeners& listener) { if (listener.weaponFired) listener.weaponFired(token, projectiles); });
}

void NotifyDirectHit(std::uint64_t token)
{
    EachListener([&](const Listeners& listener) { if (listener.directHit) listener.directHit(token); });
}

void NotifyActorReset(RE::Actor* actor)
{
    EachListener([&](const Listeners& listener) { if (listener.actorReset) listener.actorReset(actor); });
}

// The rule is asked only for the player's unbroken gear: perk rules roll dice and report procs.
template <class Rule>
WriteResult Wear(const EquipmentSelection& selected, Rule&& rule)
{
    const auto owner = selected.owner.get();
    if (owner.get() != RE::PlayerCharacter::GetSingleton() || selected.health <= 0) return {};
    const float loss = rule();
    if (!std::isfinite(loss)) return {};
    const auto used = ApplyUse(selected.health, loss, true);
    if (used.health == selected.health) return {};
    auto written = WriteCondition(selected, used.health);
    static std::atomic_uint loggedUses{};
    if (written.applied && (loggedUses.fetch_add(1) < 8 || used.broke))
        spdlog::info("condition: wear {:08X} {:.4f} -> {:.4f}, broken={}", selected.object->formID, selected.health, used.health, used.broke);
    if (used.broke && written && UnequipBroken(written)) NotifyBroke(*written.selected);
    return written;
}
std::mutex stateMutex;
EnemyConditionLedger ledger;
std::unordered_set<std::uint32_t> pendingActors;
std::deque<std::uint32_t> enemyQueue;  // under stateMutex; the actors in pendingActors once no load is running
std::atomic_uint64_t epoch{};
std::atomic_bool loading{true};
std::atomic_bool eventsReady{};
std::atomic_uint64_t combatAttackToken{};

struct WeaponFiredEvent {
    const RE::BGSObjectInstanceT<RE::TESObjectWEAP>* weapon;
    RE::NiPointer<RE::TESObjectREFR> shooter;
    const RE::BSTArray<RE::NiPointer<RE::Projectile>, RE::BSScrapArrayAllocator>* projectiles;
};
static_assert(sizeof(WeaponFiredEvent) == 0x18);
static_assert(sizeof(RE::BSTArray<RE::NiPointer<RE::Projectile>, RE::BSScrapArrayAllocator>) == 0x20);

struct EquipmentIdentity { std::optional<EquipmentSelection> selected; };
struct Attack {
    AttackClaims claims;
    std::uint64_t combatToken{};
    std::shared_ptr<EquipmentIdentity> equipment;
    RE::BGSObjectInstanceT<RE::TESObjectWEAP> weapon{nullptr, nullptr};
    RE::ObjectRefHandle owner;
    std::vector<std::shared_ptr<EquipmentIdentity>> armor;
};
struct ProjectileAttack {
    RE::ObjectRefHandle projectile;
    std::shared_ptr<Attack> attack;
};
struct ExplosionOrigin {
    RE::ObjectRefHandle explosion;
    RE::ObjectRefHandle projectile;
};
struct PendingHit {
    RE::ObjectRefHandle source;
    RE::ObjectRefHandle cause;
    RE::ObjectRefHandle target;
    RE::BGSObjectInstanceT<RE::TESObjectWEAP> weapon{nullptr, nullptr};
    std::uint32_t limb{};
    bool outgoing{};
    bool incoming{};
    bool bash{};
    bool explosion{};
};
std::mutex attackMutex;
std::unordered_map<std::uint32_t, ProjectileAttack> projectileAttacks;
std::unordered_map<std::uint64_t, std::shared_ptr<Attack>> swings;
std::vector<std::weak_ptr<EquipmentIdentity>> equipmentIdentities;
PendingProjectileHits<PendingHit> pendingHits;
std::unordered_map<std::uint32_t, ExplosionOrigin> explosionOrigins;

// Stale-entry sweeps run at most once a second per table: a dead handle only costs a map slot until then.
bool SweepDue(std::chrono::steady_clock::time_point& next)
{
    const auto now = std::chrono::steady_clock::now();
    if (now < next) return false;
    next = now + std::chrono::seconds(1);
    return true;
}
std::chrono::steady_clock::time_point nextAttackSweep{}, nextSwingSweep{}, nextIdentitySweep{};

RE::WEAPON_TYPE BaseWeaponType(const RE::BGSObjectInstanceT<RE::TESObjectWEAP>& weapon)
{
    const auto* base = weapon.object ? weapon.object->As<RE::TESObjectWEAP>() : nullptr;
    return base ? *base->weaponData.type : RE::WEAPON_TYPE::kNone;
}

std::uint64_t SwingKey(RE::ObjectRefHandle actor, RE::BGSEquipIndex equip)
{
    return (static_cast<std::uint64_t>(actor.get_handle()) << 32) | equip.index;
}

std::shared_ptr<EquipmentIdentity> BindIdentity(EquipmentSelection selected)
{
    if (SweepDue(nextIdentitySweep)) std::erase_if(equipmentIdentities, [](const auto& value) { return value.expired(); });
    for (const auto& value : equipmentIdentities) {
        const auto identity = value.lock();
        if (identity && identity->selected && identity->selected->owner == selected.owner &&
            identity->selected->object == selected.object && identity->selected->stack == selected.stack &&
            identity->selected->instance == selected.instance && identity->selected->attachments == selected.attachments)
            return identity;
    }
    auto identity = std::make_shared<EquipmentIdentity>();
    identity->selected = std::move(selected);
    equipmentIdentities.push_back(identity);
    return identity;
}

std::shared_ptr<Attack> NewAttack(RE::TESObjectREFR& owner, const RE::BGSObjectInstanceT<RE::TESObjectWEAP>& weapon, std::uint32_t equipIndex)
{
    auto attack = std::make_shared<Attack>();
    attack->combatToken = ++combatAttackToken;
    attack->owner = owner.GetHandle();
    attack->weapon = weapon;
    auto* actor = owner.As<RE::Actor>();
    if (Ready() && actor && actor->IsPlayerRef()) {
        if (auto selected = SelectEquippedWeapon(*actor, weapon, equipIndex)) attack->equipment = BindIdentity(std::move(*selected));
    }
    return attack;
}

void WearWeapon(const std::shared_ptr<Attack>& attack, bool bash)
{
    std::optional<EquipmentSelection> selected;
    {
        std::lock_guard lock(attackMutex);
        if (attack->equipment) selected = attack->equipment->selected;
    }
    if (!selected) return;
    const auto fresh = RefreshSelection(*selected);
    if (!fresh) return;
    const auto* current = rules.load();
    if (!current || !current->weaponLoss || !fresh->object->As<RE::TESObjectWEAP>()) return;
    const auto written = Wear(*fresh, [&] { return current->weaponLoss(*fresh, bash); });
    if (written.applied) {
        std::lock_guard lock(attackMutex);
        // All in-flight shots follow the engine's split/merge receipt for this same item.
        attack->equipment->selected = written.selected;
    }
}

std::vector<EquipmentSelection> ReadArmorForLimb(RE::Actor& actor, std::uint32_t limb)
{
    std::vector<std::pair<RE::TESObjectARMO*, std::uint32_t>> candidates;
    const auto* parts = actor.race ? actor.race->bodyPartData : nullptr;
    const auto* part = parts && limb < std::size(parts->partArray) ? parts->partArray[limb] : nullptr;
    if (!part || !part->data.actorValue || !actor.inventoryList) return {};
    {
        RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
        for (auto& item : actor.inventoryList->data) {
            auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor || !IsEligibleEquipment(armor) || !armor->Protects(part->data.actorValue, false)) continue;
            std::uint32_t index{};
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index)
                if (stack->IsEquipped()) candidates.emplace_back(armor, index);
        }
    }
    std::vector<EquipmentSelection> result;
    for (const auto& [armor, index] : candidates)
        if (auto selected = SelectEquipment(actor, armor, index)) result.push_back(std::move(*selected));
    return result;
}

struct CachedArmor {
    std::uint32_t owner{}, limb{};
    std::chrono::steady_clock::time_point expires;
    std::vector<EquipmentSelection> selections;
};
std::mutex armorCacheMutex;
std::vector<CachedArmor> armorCache;

std::vector<EquipmentSelection> ArmorForLimb(RE::Actor& actor, std::uint32_t limb)
{
    // Hits arrive in bursts: reuse the worn armor of a limb for a second (or until an equip). WearArmor re-validates
    // every selection.
    auto& cacheMutex = armorCacheMutex;
    auto& cache = armorCache;
    const auto now = std::chrono::steady_clock::now();
    {
        std::lock_guard lock(cacheMutex);
        for (const auto& entry : cache)
            if (entry.expires > now && entry.owner == actor.formID && entry.limb == limb) return entry.selections;
    }
    auto result = ReadArmorForLimb(actor, limb);
    std::lock_guard lock(cacheMutex);
    std::erase_if(cache, [&](const CachedArmor& entry) { return entry.expires <= now || (entry.owner == actor.formID && entry.limb == limb); });
    cache.push_back({actor.formID, limb, now + std::chrono::seconds(1), result});
    return result;
}

template <class Loss>
void WearArmor(const std::shared_ptr<EquipmentIdentity>& identity, Loss&& loss)
{
    std::optional<EquipmentSelection> selected;
    { std::lock_guard lock(attackMutex); selected = identity->selected; }
    if (!selected) return;
    const auto fresh = RefreshSelection(*selected);
    if (!fresh || !fresh->stack->IsEquipped()) return;
    const auto* armor = fresh->object->As<RE::TESObjectARMO>();
    // Power armor wears through the engine's own limb damage (powerArmorLoss).
    if (!armor || armor->HasKeyword(RE::PowerArmor::GetArmorKeyword())) return;
    const auto written = Wear(*fresh, [&] { return loss(*fresh); });
    if (written.applied) {
        std::lock_guard lock(attackMutex);
        identity->selected = written.selected;
    }
}

// Counts hits as the engine does for power armor: no attack claims, no attacker needed, and an explosion (whose hit
// names no limb) reaches every limb it touched. A piece over several of them wears once.
void QueueArmorHit(RE::Actor& player, const RE::HitData& hit)
{
    std::vector<std::uint32_t> limbs;
    const auto source = hit.sourceRef.get();
    // Non-const: CommonLib's const BSSimpleList::begin does not compile.
    if (RE::Explosion* explosion = source ? source->IsExplosion() : nullptr) {
        for (const auto* target : explosion->targetList)
            if (target && target->ref == player.GetHandle())
                for (const auto& exploded : target->limbArray) limbs.push_back(static_cast<std::uint32_t>(exploded.limb.underlying()));
    } else {
        limbs.push_back(hit.damageLimb.underlying());
    }
    std::vector<std::shared_ptr<EquipmentIdentity>> pieces;
    for (const auto limb : limbs)
        for (auto& selected : ArmorForLimb(player, limb)) {
            std::lock_guard lock(attackMutex);
            auto identity = BindIdentity(std::move(selected));
            if (!std::ranges::contains(pieces, identity)) pieces.push_back(std::move(identity));
        }
    if (pieces.empty()) return;
    F4SE::GetTaskInterface()->AddTask([pieces = std::move(pieces), damage = hit.totalDamage, types = HitDamageTypes(hit), generation = epoch.load()] {
        const auto wear = armorWear.load();
        auto* wearer = RE::PlayerCharacter::GetSingleton();
        if (loading || generation != epoch || !wear || !wearer || !Ready()) return;
        for (const auto& identity : pieces)
            WearArmor(identity, [&](const EquipmentSelection& armor) { return wear(armor, ArmorHitDamage(*wearer, damage, types, armor)); });
    });
}

void DispatchHit(const std::shared_ptr<Attack>& attack, const PendingHit& hit)
{
    if (!Ready()) return;
    if (attack->owner != hit.cause) return;
    bool wearWeapon{};
    {
        std::lock_guard lock(attackMutex);
        if (!attack->weapon.object && !attack->equipment) attack->weapon = hit.weapon;
        if ((!hit.explosion || hit.weapon.object) && (attack->weapon.object != hit.weapon.object ||
            attack->weapon.instanceData != hit.weapon.instanceData)) return;
        wearWeapon = hit.outgoing && attack->claims.ClaimWeapon();
    }
    const auto generation = epoch.load();
    if (wearWeapon) {
        F4SE::GetTaskInterface()->AddTask([attack, bash = hit.bash, generation] {
            if (!loading && generation == epoch) WearWeapon(attack, bash);
        });
    }
    if (hit.incoming) {
        const auto target = hit.target.get();
        auto* actor = target ? target->As<RE::Actor>() : nullptr;
        if (!actor || !actor->IsPlayerRef()) return;
        for (auto& selected : ArmorForLimb(*actor, hit.limb)) {
            std::shared_ptr<EquipmentIdentity> identity;
            {
                std::lock_guard lock(attackMutex);
                identity = BindIdentity(std::move(selected));
                if (!attack->claims.ClaimArmor(reinterpret_cast<std::uintptr_t>(identity.get()))) continue;
                attack->armor.push_back(identity);
            }
            F4SE::GetTaskInterface()->AddTask([attack, identity, generation] {
                const auto* current = rules.load();
                if (loading || generation != epoch || !current || !current->armorLoss) return;
                RE::BGSObjectInstanceT<RE::TESObjectWEAP> incoming{nullptr, nullptr};
                { std::lock_guard lock(attackMutex); incoming = attack->weapon; }
                WearArmor(identity, [&](const EquipmentSelection& armor) { return current->armorLoss(armor, incoming); });
            });
        }
    }
}

class FiredSink final : public RE::BSTEventSink<WeaponFiredEvent> {
    RE::BSEventNotifyControl ProcessEvent(const WeaponFiredEvent& event, RE::BSTEventSource<WeaponFiredEvent>*) override
    {
        if (!eventsReady || loading || !event.weapon || !event.shooter || !event.projectiles) return RE::BSEventNotifyControl::kContinue;
        const bool hasProjectile = std::ranges::any_of(*event.projectiles,
            [](const auto& projectile) { return static_cast<bool>(projectile); });
        std::shared_ptr<Attack> attack;
        std::vector<PendingHit> waiting;
        bool wearWeapon{};
        const bool player = event.shooter->IsPlayerRef();
        {
            std::lock_guard lock(attackMutex);
            if (SweepDue(nextAttackSweep)) {
                std::erase_if(projectileAttacks, [](const auto& entry) { return !entry.second.projectile.get(); });
                std::erase_if(explosionOrigins, [](const auto& entry) { return !entry.second.explosion.get(); });
                pendingHits.Prune([](const auto& hit) { return static_cast<bool>(hit.source.get()); });
            }
            attack = NewAttack(*event.shooter, *event.weapon, fusionframework::lefthand::FiringIndex());
            wearWeapon = attack->equipment && WearsWhenFired(BaseWeaponType(*event.weapon), hasProjectile) && attack->claims.ClaimWeapon();
            for (const auto& projectile : *event.projectiles) {
                if (!projectile) continue;
                auto handle = projectile->GetHandle();
                const auto key = handle.get_handle();
                projectileAttacks.insert_or_assign(key, ProjectileAttack{handle, attack});
                auto early = pendingHits.Take(key);
                waiting.insert(waiting.end(), early.begin(), early.end());
                for (const auto& [explosionKey, origin] : explosionOrigins) {
                    if (origin.projectile != handle) continue;
                    projectileAttacks.insert_or_assign(explosionKey, ProjectileAttack{origin.explosion, attack});
                    early = pendingHits.Take(explosionKey);
                    waiting.insert(waiting.end(), early.begin(), early.end());
                }
            }
        }
        // Outside attackMutex: a listener may call back into the condition API.
        if (player) NotifyWeaponFired(attack->combatToken, *event.projectiles);
        if (player && Ready()) {
            static std::atomic_uint logged{};
            if (logged.fetch_add(1) < 8)
                spdlog::info("condition: shot {:08X}, projectiles={}, selected={}",
                    event.weapon->object ? event.weapon->object->formID : 0, event.projectiles->size(), wearWeapon);
        }
        if (wearWeapon) {
            const auto generation = epoch.load();
            F4SE::GetTaskInterface()->AddTask([attack, generation] {
                if (!loading && generation == epoch) WearWeapon(attack, false);
            });
        }
        for (const auto& hit : waiting) DispatchHit(attack, hit);
        return RE::BSEventNotifyControl::kContinue;
    }
};
FiredSink firedSink;

class HitSink final : public RE::BSTEventSink<RE::TESHitEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*) override
    {
        if (!eventsReady || loading || !event.usesHitData || !event.target) return RE::BSEventNotifyControl::kContinue;
        const auto& hit = event.hitData;
        if (!ValidConditionHit(true,
            hit.flags.underlying(), hit.healthDamage, hit.reflectedDamage)) return RE::BSEventNotifyControl::kContinue;
        bool incoming = event.target->IsPlayerRef();
        if (incoming && armorWear.load() && Ready()) {
            if (auto* player = event.target->As<RE::Actor>()) QueueArmorHit(*player, hit);
            incoming = false;
        }
        if (!event.cause) return RE::BSEventNotifyControl::kContinue;
        const bool outgoing = event.cause->IsPlayerRef();
        if (!outgoing && !incoming) return RE::BSEventNotifyControl::kContinue;
        PendingHit pending;
        pending.source = hit.sourceRef;
        pending.cause = event.cause->GetHandle();
        pending.target = event.target->GetHandle();
        pending.weapon = hit.weapon;
        pending.limb = hit.damageLimb.underlying();
        pending.outgoing = outgoing;
        pending.incoming = incoming;
        const bool melee = hit.flags.any(RE::HitData::Flag::kMeleeAttack, RE::HitData::Flag::kBash, RE::HitData::Flag::kTimedBash);
        pending.bash = IsBashHit(BaseWeaponType(hit.weapon), melee, hit.flags.any(RE::HitData::Flag::kBash, RE::HitData::Flag::kTimedBash));
        pending.explosion = hit.flags.any(RE::HitData::Flag::kExplosion);
        std::shared_ptr<Attack> attack;
        {
            std::lock_guard lock(attackMutex);
            if (melee) {
                const auto found = swings.find(SwingKey(event.cause->GetHandle(), hit.equipIndex));
                if (found != swings.end()) attack = found->second;
            } else {
                auto handle = hit.sourceRef;
                const auto found = projectileAttacks.find(handle.get_handle());
                if (found != projectileAttacks.end()) attack = found->second.attack;
                else pendingHits.Add(handle.get_handle(), pending);
            }
        }
        if (attack && pending.outgoing && !pending.explosion)
            NotifyDirectHit(attack->combatToken);
        if (attack) DispatchHit(attack, pending);
        return RE::BSEventNotifyControl::kContinue;
    }
};
HitSink hitSink;

void InitializeEnemy(RE::Actor& actor)
{
    if (!eventsReady || !Ready() || actor.IsPlayerRef()) return;
    const auto id = actor.formID;
    if (!actor.inventoryList) return;
    {
        std::lock_guard lock(stateMutex);
        const bool teammate = (actor.niFlags.flags & (1U << 26)) != 0;
        if (!ledger.Begin(id, teammate)) return;
    }
    const auto* current = rules.load();
    if (!current || !current->startingCondition) return;
    std::unordered_set<RE::TESBoundObject*> unreachable;
    for (;;) {
        RE::TESBoundObject* object{};
        const RE::BGSInventoryItem::Stack* bare{};
        std::uint32_t stackID{};
        {
            RE::BSAutoReadLock inventoryLock{actor.inventoryList->rwLock};
            std::lock_guard stateLock(stateMutex);
            for (auto& item : actor.inventoryList->data) {
                if (!item.object || !item.object->As<RE::TESObjectWEAP>() || !IsEligibleEquipment(item.object) ||
                    unreachable.contains(item.object) || ledger.Protected(id, item.object->formID)) continue;
                std::uint32_t index{};
                for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                    if (!stack->count || (stack->extra && stack->extra->GetByType<RE::ExtraHealth>())) continue;
                    object = item.object;
                    stackID = index;
                    bare = stack;
                    break;
                }
                if (object) break;
            }
        }
        if (!object) break;
        const auto selected = SelectEquipment(actor, object, stackID);
        // An inventory can list one item twice. Lookups stop at the first entry, so the second would be tried forever.
        if (selected && selected->stack.get() != bare) {
            unreachable.insert(object);
            continue;
        }
        const auto health = selected ? current->startingCondition(actor, *selected) : std::nullopt;
        const bool written = selected && health && WriteCondition(*selected, *health);
        if (!written) {
            std::lock_guard lock(stateMutex);
            ledger.ResetInventory(id);
            break;
        }
    }
}

void QueueEnemy(std::uint32_t formID)
{
    if (!eventsReady || !Ready()) return;
    std::lock_guard lock(stateMutex);
    if (pendingActors.insert(formID).second && !loading) enemyQueue.push_back(formID);
}

// Game thread. A cell load or a loaded save queues dozens of actors at once; a few per frame keeps it off one frame.
void InitializeQueuedEnemies()
{
    constexpr std::size_t kPerTick = 4;
    std::vector<std::uint32_t> batch;
    {
        std::lock_guard lock(stateMutex);
        if (loading) return;
        while (batch.size() < kPerTick && !enemyQueue.empty()) {
            batch.push_back(enemyQueue.front());
            enemyQueue.pop_front();
            pendingActors.erase(batch.back());
        }
    }
    for (const auto formID : batch)
        if (auto* actor = RE::TESForm::GetFormByID<RE::Actor>(formID)) InitializeEnemy(*actor);
}

class ActorSink final : public RE::BSTEventSink<RE::TESObjectLoadedEvent>,
    public RE::BSTEventSink<RE::TESContainerChangedEvent>, public RE::BSTEventSink<RE::TESFormDeleteEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::TESObjectLoadedEvent& event, RE::BSTEventSource<RE::TESObjectLoadedEvent>*) override
    {
        if (event.loaded && RE::TESForm::GetFormByID<RE::Actor>(event.formID)) QueueEnemy(event.formID);
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (player && event.oldContainerFormID == player->formID && event.newContainerFormID && event.itemCount > 0 &&
            RE::TESForm::GetFormByID<RE::Actor>(event.newContainerFormID)) {
            std::lock_guard lock(stateMutex);
            ledger.ProtectTransfer(event.newContainerFormID, event.baseObjectFormID);
        } else if (!event.oldContainerFormID && event.itemCount > 0 && event.newContainerFormID &&
            RE::TESForm::GetFormByID<RE::Actor>(event.newContainerFormID)) {
            { std::lock_guard lock(stateMutex); ledger.ResetInventory(event.newContainerFormID); }
            QueueEnemy(event.newContainerFormID);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
    RE::BSEventNotifyControl ProcessEvent(const RE::TESFormDeleteEvent& event, RE::BSTEventSource<RE::TESFormDeleteEvent>*) override
    {
        std::lock_guard lock(stateMutex);
        ledger.Erase(event.formID);
        pendingActors.erase(event.formID);
        return RE::BSEventNotifyControl::kContinue;
    }
};
ActorSink actorSink;

using ResetInventory = void (*)(RE::Actor*, bool);
using WeaponSwing = void (*)(RE::Actor*, RE::BGSEquipIndex);
ResetInventory originalReset{};
WeaponSwing originalSwing{};

void Reset(RE::Actor* actor, bool leveledOnly)
{
    {
        // ResetInventory re-rolls the actor's container lists; leveled-list mods read the subject.
        const fusionframework::rolls::Scoped subject{{actor, nullptr}};
        originalReset(actor, leveledOnly);
    }
    NotifyActorReset(actor);
    if (!eventsReady || !actor || actor->IsPlayerRef() || loading) return;
    { std::lock_guard lock(stateMutex); ledger.ResetInventory(actor->formID); }
    QueueEnemy(actor->formID);
}

void Swing(RE::Actor* actor, RE::BGSEquipIndex equip)
{
    if (eventsReady && actor && !loading) {
        RE::BGSObjectInstance equipped{nullptr, nullptr};
        actor->GetEquippedItem(&equipped, equip);
        auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
        const RE::BGSObjectInstanceT<RE::TESObjectWEAP> object{weapon, equipped.instanceData.get()};
        std::lock_guard lock(attackMutex);
        if (SweepDue(nextSwingSweep)) std::erase_if(swings, [](const auto& entry) { return !entry.second->owner.get(); });
        swings.insert_or_assign(SwingKey(actor->GetHandle(), equip), NewAttack(*actor, object, equip.index));
    }
    originalSwing(actor, equip);
}

// Late among explosion listeners (FusionFramework runs them in ascending order).
void Spawned(RE::Explosion* explosion, const fusionframework::explosions::SpawnData& data)
{
    const auto projectile = data.source && data.source->IsProjectile() ? data.source->GetHandle() : RE::ObjectRefHandle{};
    if (!eventsReady || loading || !projectile || !explosion) return;
    auto handle = explosion->GetHandle();
    std::shared_ptr<Attack> attack;
    std::vector<PendingHit> waiting;
    {
        std::lock_guard lock(attackMutex);
        explosionOrigins.insert_or_assign(handle.get_handle(), ExplosionOrigin{handle, projectile});
        auto source = projectile;
        if (const auto found = projectileAttacks.find(source.get_handle()); found != projectileAttacks.end()) {
            attack = found->second.attack;
            projectileAttacks.insert_or_assign(handle.get_handle(), ProjectileAttack{handle, attack});
            waiting = pendingHits.Take(handle.get_handle());
        }
    }
    if (attack) for (const auto& hit : waiting) DispatchHit(attack, hit);
}

template <class Function>
bool HookOnce(REL::VariantID id, Function replacement, Function& original)
{
    if (original) return true;
    return fusionframework::hooks::Install(
        {id, reinterpret_cast<void*>(replacement), reinterpret_cast<void**>(&original)}, "condition event");
}
}

bool EventsReady()
{
    return eventsReady.load();
}

void ForgetWornArmor()
{
    std::lock_guard lock(armorCacheMutex);
    armorCache.clear();
}

static bool InstallEvents()
{
    if (eventsReady) return true;
    if (!HookOnce(ids::Condition::ActorResetInventory, &Reset, originalReset) ||
        !HookOnce(ids::Condition::ActorWeaponSwingCallback, &Swing, originalSwing) ||
        !fusionframework::explosions::AddListener(100, Spawned)) return false;
    using Register = void (*)(RE::BSTEventSink<WeaponFiredEvent>*);
    REL::Relocation<Register>{ids::Condition::RegisterWeaponFiredEvent}(&firedSink);
    RE::TESHitEvent::GetEventSource()->RegisterSink(&hitSink);
    RE::TESObjectLoadedEvent::GetEventSource()->RegisterSink(&actorSink);
    RE::TESContainerChangedEvent::GetEventSource()->RegisterSink(&actorSink);
    RE::TESFormDeleteEvent::GetEventSource()->RegisterSink(&actorSink);
    fusionframework::task::Every(std::chrono::milliseconds(16), [] {
        std::lock_guard lock(stateMutex);
        return !loading && !enemyQueue.empty();
    }, InitializeQueuedEnemies);
    eventsReady = true;
    spdlog::info("condition: shot, swing, armor-hit and enemy inventory events installed");
    return true;
}

const Rules* CurrentRules() { return rulesReady ? rules.load() : nullptr; }
bool Ready() { return rulesReady.load(); }

bool SetRules(const Rules* value)
{
    if (value && !(InstallRuleHooks() && InstallEvents())) {
        spdlog::error("condition: equip, combat, power armor or event hooks unavailable; rules not registered");
        return false;
    }
    rules = value;
    rulesReady = value != nullptr;
    NotifyChanged();
    spdlog::info("condition: rules {}", value ? "registered" : "removed");
    return true;
}

void SetArmorWear(ArmorWear wear) { armorWear = wear; }

void SetBreakListener(BreakListener listener) { breakListener = listener; }

void NotifyBroke(const EquipmentSelection& item)
{
    if (const auto listener = breakListener.load()) listener(item);
}

bool AddListeners(const Listeners& value)
{
    if (!InstallEvents()) return false;
    std::lock_guard lock(listenerMutex);
    listeners.push_back(value);
    return true;
}

void BeforeLoad()
{
    loading = true;
    ++epoch;
    { std::lock_guard lock(stateMutex); pendingActors.clear(); enemyQueue.clear(); }
    {
        std::lock_guard lock(attackMutex);
        projectileAttacks.clear();
        swings.clear();
        equipmentIdentities.clear();
        pendingHits.Clear();
        explosionOrigins.clear();
    }
}

void AfterLoad()
{
    if (!eventsReady) return;
    std::unordered_set<std::uint32_t> pending;
    { std::lock_guard lock(stateMutex); pending.swap(pendingActors); loading = false; }
    if (const auto* processes = RE::ProcessLists::GetSingleton())
        for (const auto& handle : processes->highActorHandles)
            if (const auto actor = handle.get()) pending.insert(actor->formID);
    for (const auto actor : pending) QueueEnemy(actor);
}

void Revert()
{
    BeforeLoad();
    std::lock_guard lock(stateMutex);
    ledger.actors.clear();
}

void Save(const F4SE::SerializationInterface* serial)
{
    if (!eventsReady) return;
    std::vector<std::uint32_t> words;
    {
        std::lock_guard lock(stateMutex);
        words = ledger.Encode();
    }
    if (!serial->OpenRecord(kEnemyConditionSaveTag, saveVersion) || (!words.empty() &&
        !serial->WriteRecordData(words.data(), static_cast<std::uint32_t>(words.size() * sizeof(std::uint32_t)))))
        spdlog::error("condition: enemy condition ledger save failed");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type,
    std::uint32_t version, std::uint32_t length)
{
    if (type != kEnemyConditionSaveTag) return false;
    if (version != saveVersion || length % sizeof(std::uint32_t) || length > 64U * 1024 * 1024) {
        spdlog::error("condition: invalid enemy condition ledger");
        return true;
    }
    std::vector<std::uint32_t> words(length / sizeof(std::uint32_t));
    if (length && serial->ReadRecordData(words.data(), length) != length) return true;
    auto restored = EnemyConditionLedger::Decode(words, [serial](auto id) { return serial->ResolveFormID(id); });
    if (!restored) return true;
    std::lock_guard lock(stateMutex);
    ledger = std::move(*restored);
    return true;
}
}
