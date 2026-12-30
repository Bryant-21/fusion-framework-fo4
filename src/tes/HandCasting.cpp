#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/tes/HandCasting.h"
#include "fusionframework/tes/HandCastingRules.h"
#include "../FireLocation.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "HandCastingRuntime.h"
#include "fusionframework/ActorUpdate.h"
#include "fusionframework/AnimationBridgeAPI.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/InputHandlers.h"
#include "fusionframework/MouseButtons.h"
#include "fusionframework/Projectiles.h"
#include "fusionframework/tes/ShieldEquipment.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <initializer_list>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

extern "C" const FusionAnimationBridgeAPI* FusionFramework_GetAnimationBridgeAPI();

// Skyrim hand and voice casting for actors whose graph has no magic states (FO4 human graphs, the player, graphless
// creatures). FO4 kept Skyrim's caster pipeline: the player's attack and aim buttons already reach
// AttackBlockHandler::HandleMagicEvent per hand, and the AI casts through the same ActorMagicCaster. Only the graph is
// missing. Each caster step asks it to take a source action (SourceActionMap::DoAction) and then waits for its events.
// Here the action counts as taken, and the steps the graph events would make (BeginCast* -> StartCharge,
// MLh/MRh/Voice_SpellFire_Event -> ReleaseCast) run in the per-actor update. Casts a registered caster owner drives
// (Northern Fables' creature casting) are skipped.
//
// Also restored here: the left hand for spells (FO4 stubbed the slot -> casting source mapping to "right"), and item
// charge. FO4 still selects a staff's enchantment into the right hand on equip and charges its casts to
// RIGHT_ITEM_CHARGE. But it casts on-hit weapon enchantments without draining the charge, and it never writes the
// charge back to the item (Actor::RefreshItemCharge is a stub), so each equip refilled it.
namespace fusionframework::tes::hands {
namespace {

using Caster = RE::MagicCaster;

struct CasterLayout {
    std::byte padding[0x28];
    RE::MagicItem* currentSpell;  // 28
    std::int32_t state;           // 30
    std::byte padding2[0xB8 - 0x34];
    RE::Actor* actor;       // B8
    RE::NiNode* magicNode;  // C0
    std::byte padding3[0xF4 - 0xC8];
    std::int32_t source;  // F4
};
static_assert(offsetof(CasterLayout, currentSpell) == 0x28);
static_assert(offsetof(CasterLayout, state) == 0x30);
static_assert(offsetof(CasterLayout, actor) == 0xB8);
static_assert(offsetof(CasterLayout, magicNode) == 0xC0);
static_assert(offsetof(CasterLayout, source) == 0xF4);

enum : std::int32_t { kRequest = 1, kCharge = 2, kReady = 3, kCast = 4, kFindTargets = 5 };
// MagicSystem enums (opaque in CommonLib).
constexpr int kFireAndForget = 1, kConcentration = 2, kTouch = 1, kStaffEnchantment = 12;
constexpr float kClipReleaseTimeout = 3.0F;
constexpr float kAiReleaseTimeout = 5.0F;
constexpr float kCastingHandHeight = 0.85F;  // of the eye level

using DoActionFn = bool (*)(RE::Actor*, std::uint32_t);
using SourceForSlotFn = std::int32_t (*)(RE::Actor*, const RE::BGSEquipSlot*);
using EquipSlotFn = RE::BGSEquipSlot* (*)(RE::Actor*, std::int32_t);
// Actor::CombatHit's per-enchantment lambda.
struct StrikeContext {
    RE::Actor* actor;
    const std::uint32_t* equipIndex;
    RE::TESObjectREFR** target;
    RE::TESBoundObject** weapon;
};
using EquipSpellFn = bool (*)(RE::ActorEquipManager*, RE::Actor*, RE::SpellItem*, const RE::BGSEquipSlot*);
using StrikeFn = std::uint64_t (*)(StrikeContext*, RE::MagicItem*);

using MagicNodeFn = RE::NiNode* (*)(Caster*);
using RightAttackFn = void (*)(RE::AttackBlockHandler*, const RE::ButtonEvent*);
using LaunchFn = void* (*)(void*, const RE::ProjectileLaunchData&);

DoActionFn originalDoAction{};
using CanCastFn = bool (*)(RE::Actor*, std::int32_t);
CanCastFn originalCanCast{};
struct CombatInventoryLayout {
    struct Controller {
        std::byte padding[0x68];
        RE::ActorHandle attacker;  // 68
    };
    Controller* controller;  // 00
};
static_assert(offsetof(CombatInventoryLayout::Controller, attacker) == 0x68);
using VerifyEquippedItemsFn = void (*)(CombatInventoryLayout*);
VerifyEquippedItemsFn originalVerifyEquippedItems{};
LaunchFn originalLaunch{};
MagicNodeFn originalMagicNode{};
RightAttackFn originalRightAttack{};
SourceForSlotFn originalSourceForSlot{};
EquipSlotFn originalEquipSlot{};
EquipSpellFn originalEquipSpell{};
StrikeFn originalStrike{};
RE::BGSEquipSlot* leftHand{};
RE::BGSEquipSlot* rightHand{};
RE::BGSEquipSlot* eitherHand{};
RE::BGSEquipSlot* bothHands{};

// Appended on the game thread, read on any thread.
std::array<CasterOwner, 4> owners{};
std::atomic<std::size_t> ownerCount{};

std::span<const CasterOwner> Owners()
{
    return std::span(owners).first(ownerCount.load(std::memory_order_acquire));
}

bool Managed(Caster* caster)
{
    return std::ranges::any_of(Owners(), [caster](const CasterOwner& owner) { return owner.manages && owner.manages(caster); });
}

CasterLayout& Layout(Caster* caster)
{
    return *reinterpret_cast<CasterLayout*>(caster);
}

// A graph with Skyrim magic states declares the caster ready variables.
bool HasMagicGraph(const RE::Actor& actor)
{
    static const RE::BSFixedString left("bMLh_Ready"), right("bMRh_Ready");
    const auto& graph = static_cast<const RE::IAnimationGraphManagerHolder&>(actor);
    bool value{};
    return graph.GetGraphVariableImplBool(left, value) || graph.GetGraphVariableImplBool(right, value);
}

bool DoAction(RE::Actor* actor, std::uint32_t action)
{
    if (actor && !HasMagicGraph(*actor)) return true;
    return originalDoAction(actor, action);
}

// The combat AI casts only from a hand whose ready variable is set: without a magic graph no NPC ever cast.
bool CanCast(RE::Actor* actor, std::int32_t source)
{
    return originalCanCast(actor, source) ||
        ((source == 0 || source == 1) && actor->GetWeaponMagicDrawn() && !actor->boolFlags.any(RE::Actor::BOOL_FLAGS::kCastingDisabled) &&
            !HasMagicGraph(*actor));
}

std::int32_t SourceForSlot(RE::Actor* actor, const RE::BGSEquipSlot* slot)
{
    return slot && slot == leftHand ? 0 : originalSourceForSlot(actor, slot);
}

RE::BGSEquipSlot* EquipSlot(RE::Actor* actor, std::int32_t source)
{
    return source == 0 ? leftHand : originalEquipSlot(actor, source);
}

// ActorEquipManager::Equip drops the requested slot when the race has flags2 bit 19 (CanUseCrippledLimbs; HumanRace has
// it) and records the spell's own slot, EitherHand. A right-hand spell and a shield then took each other off. Clearing
// the bit instead would bring back the check that refuses an equip with a crippled arm.
bool EquipSpell(RE::ActorEquipManager* manager, RE::Actor* actor, RE::SpellItem* spell, const RE::BGSEquipSlot* slot)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!spell || actor != player || !eitherHand || spell->equipSlot != eitherHand) return originalEquipSpell(manager, actor, spell, slot);
    if (slot == leftHand) {
        const bool equipped = originalEquipSpell(manager, actor, spell, slot);
        // The engine notes the shield this takes off and puts it back with the next one-handed weapon, over the spell.
        player->lastOneHandItems.clear();
        return equipped;
    }
    spell->equipSlot = rightHand;
    const bool equipped = originalEquipSpell(manager, actor, spell, slot);
    spell->equipSlot = eitherHand;
    return equipped;
}

template <class Match>
void WriteBackCharge(RE::Actor& actor, const RE::ActorValueInfo& resource, Match matches)
{
    auto* list = actor.inventoryList;
    if (!list) return;
    static REL::Relocation<void (*)(RE::ExtraDataList*, float)> setCharge{ ids::HandCasting::SetCurrentCharge };
    const float value = std::max(0.0F, actor.GetActorValue(resource));
    const RE::BSAutoReadLock lock{ list->rwLock };
    for (auto& item : list->data) {
        if (!item.object || !matches(item.object)) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
            if (stack->IsEquipped() && stack->extra) setCharge(stack->extra.get(), value);
    }
}

// The native lambda checks the charge (and shows the insufficient-charge message) but never spends it.
std::uint64_t Strike(StrikeContext* context, RE::MagicItem* item)
{
    auto* actor = context ? context->actor : nullptr;
    const RE::ActorValueInfo* resource{};
    float cost{};
    if (actor && item && static_cast<int>(item->GetCastingType()) == kFireAndForget && static_cast<int>(item->GetDelivery()) == kTouch) {
        static REL::Relocation<std::int32_t (*)(RE::Actor*, std::uint32_t)> sourceFor{ ids::HandCasting::CastingSourceForIndex };
        static REL::Relocation<const RE::ActorValueInfo* (*)(const RE::MagicItem*, std::int32_t)> resourceFor{ ids::Magic::GetAssociatedResource };
        static REL::Relocation<float (*)(const RE::MagicItem*, RE::Actor*)> costOf{ ids::Magic::MagicItemGetCost };
        resource = resourceFor(item, sourceFor(actor, *context->equipIndex));
        cost = std::floor(costOf(item, actor));
        // Cost 0 (FO4 legendary effects) stays free; a refused cast spends nothing.
        if (!resource || cost <= 0.0F || actor->GetActorValue(*resource) < cost) resource = nullptr;
    }
    const auto result = originalStrike(context, item);
    if (resource) {
        actor->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *resource, -cost);
        const auto* weapon = *context->weapon;
        WriteBackCharge(*actor, *resource, [weapon](const RE::TESBoundObject* object) { return object == weapon; });
    }
    return result;
}

void StartCharge(Caster* caster)
{
    static REL::Relocation<void (*)(Caster*)> call{ ids::HandCasting::StartCharge };
    call(caster);
}
void StartCast(Caster* caster)
{
    static REL::Relocation<void (*)(Caster*)> call{ ids::HandCasting::StartCast };
    call(caster);
}
bool ReleaseCast(Caster* caster)
{
    static REL::Relocation<bool (*)(Caster*, RE::TESBoundObject*, bool)> call{ ids::HandCasting::ReleaseCast };
    return call(caster, nullptr, true);
}
void InterruptCast(Caster* caster)
{
    static REL::Relocation<void (*)(Caster*, bool)> call{ ids::HandCasting::InterruptCast };
    call(caster, true);
}

// FO4 skeletons (3rd and 1st person) have no Skyrim magic nodes, and without one the projectile starts at the feet.
// Hands use the visible skeleton; the voice uses the 1st-person camera node, else the 3rd-person head.
void SeedMagicNode(RE::Actor& actor, Caster* caster, unsigned source, bool refresh = false)
{
    auto& node = Layout(caster).magicNode;
    if (node && !refresh) return;
    const bool firstPerson = &actor == RE::PlayerCharacter::GetSingleton() && !actor.Is3rdPersonVisible();
    const auto find = [&](bool first, const char* name) -> RE::NiNode* {
        auto* root = actor.Get3D(first);
        auto* object = root ? RE::BSUtilities::GetObjectByName(root, RE::BSFixedString(name), true, true) : nullptr;
        return object ? object->IsNode() : nullptr;
    };
    RE::NiNode* found{};
    if (source == 2) {
        if (firstPerson) found = find(true, "Camera");
        for (const char* name : { "NPC Head MagicNode [Hmag]", "HEAD" })
            if (!found) found = find(false, name);
    } else {
        for (const char* name : { source == 0 ? "NPC L MagicNode [LMag]" : "NPC R MagicNode [RMag]", source == 0 ? "LArm_Hand" : "RArm_Hand" })
            if (!found) found = find(firstPerson, name);
    }
    if (found) node = found;
}

// The staff's charge, spent by the caster, is kept on the staff (equip refreshes the actor value from it). Source 0 is
// the left hand (a staff a left-hand equip put there).
void StoreStaffCharge(RE::Actor& actor, const RE::MagicItem* spell, unsigned source)
{
    auto* values = RE::ActorValue::GetSingleton();
    auto* resource = source == 0 ? values->leftItemCharge : values->rightItemCharge;
    if (!resource) return;
    WriteBackCharge(actor, *resource, [spell](const RE::TESBoundObject* object) {
        const auto* weapon = object->As<RE::TESObjectWEAP>();
        return weapon && weapon->formEnchanting == spell;
    });
}

// Casters whose bridged cast clip is playing: FO4's own Left/Right/VoiceSpellFireHandler releases them on the clip's
// SpellFire event; the time left is the fallback for a clip without one.
std::mutex clipMutex;
std::unordered_map<Caster*, float> clipCasts;

bool AwaitClip(Caster* caster, std::int32_t state, float delta)
{
    const std::scoped_lock lock(clipMutex);
    const auto found = clipCasts.find(caster);
    if (found == clipCasts.end()) return false;
    if (state == kRequest || state > kCast || (found->second -= delta) <= 0.0F) {
        clipCasts.erase(found);
        return false;
    }
    return state == kCast;
}

// A consumer's casting graph (Northern Fables: skyrim-anim-states, B21_AB_SkyrimWeapons.esp). An actor keyword per hand
// selects the casting subgraph blocks; none registered, none set.
std::atomic<RE::BGSKeyword*> handKeywords[2]{};  // left, right
// Actor update: the keywords this session put on each actor (bit 0 left, bit 1 right); actors checked for saved ones.
std::unordered_map<RE::Actor*, std::uint8_t> keywordMasks;
std::unordered_set<RE::Actor*> keywordChecked;

bool Castable(const RE::MagicItem* item)
{
    return item && item->GetFormType() == RE::ENUM_FORM_ID::kSPEL && static_cast<int>(item->GetCastingType()) != 0;
}

// FO4 records one equipped item per equip index and a spell in either hand takes index 0. With a different spell in each
// hand the combat AI therefore found one of them unequipped every second, put it away and broke off its cast.
void VerifyEquippedItems(CombatInventoryLayout* inventory)
{
    const auto actor = inventory->controller->attacker.get();
    if (actor && actor->selectedSpell[0] != actor->selectedSpell[1] && Castable(actor->selectedSpell[0]) && Castable(actor->selectedSpell[1])) return;
    originalVerifyEquippedItems(inventory);
}

// The engine knows firing points for guns only. Without one the combat AI took a spell's line of fire from its caster's
// feet, where the ground is in the way, and never released an aimed spell.
bool SpellFireLocation(RE::Actor& actor, std::uint32_t, RE::NiPoint3& offset)
{
    if (&actor == RE::PlayerCharacter::GetSingleton() || (!Castable(actor.selectedSpell[0]) && !Castable(actor.selectedSpell[1]))) return false;
    offset.z = actor.GetCurrentEyeLevel() * kCastingHandHeight;
    return true;
}

// A spell in either hand is itself the equipped item of index 0, so only a weapon counts.
bool BareRightHand(RE::Actor& actor)
{
    RE::BGSObjectInstance item{ nullptr, nullptr };
    if (actor.currentProcess) actor.GetEquippedItem(&item, RE::BGSEquipIndex{ 0 });
    const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
    return !weapon || (actor.race && weapon == actor.race->unarmedWeapon);
}

// The hand slots a shield (in the left hand) or a two-handed weapon (in the right) takes, a spell in the left hand too.
bool LeftHandTaken(RE::Actor& player)
{
    if (EquippedShield(player)) return true;
    RE::BGSObjectInstance item{ nullptr, nullptr };
    if (player.currentProcess) player.GetEquippedItem(&item, RE::BGSEquipIndex{ 0 });
    const auto* weapon = item.object ? item.object->As<RE::TESObjectWEAP>() : nullptr;
    return weapon && bothHands && weapon->GetEquipSlot(item.instanceData.get()) == bothHands;
}

// FO4 records one item per equip index and a spell in either hand takes the right hand's, so the next thing in the right
// hand replaces the left spell's record. A shield or a two-handed weapon equipped after that finds no spell to take off.
void FreeLeftHand()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* spell = player && Castable(player->selectedSpell[0]) ? static_cast<RE::SpellItem*>(player->selectedSpell[0]) : nullptr;
    if (!spell || !LeftHandTaken(*player)) return;
    static REL::Relocation<void (*)(RE::ActorEquipManager*, RE::Actor*, RE::SpellItem*, const RE::BGSEquipSlot*)> unequip{ ids::HandCasting::UnequipSpell };
    unequip(RE::ActorEquipManager::GetSingleton(), player, spell, leftHand);
    spdlog::info("hand casting: the left hand's spell {:08X} made way for a shield or a two-handed weapon", spell->GetFormID());
}

// Actor updates stop while the Pip-Boy is open, tasks do not.
class EquipWatch final : public RE::BSTEventSink<RE::TESEquipEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent& event, RE::BSTEventSource<RE::TESEquipEvent>*) override
    {
        if (event.equipped && event.actor.get() == RE::PlayerCharacter::GetSingleton()) F4SE::GetTaskInterface()->AddTask(&FreeLeftHand);
        return RE::BSEventNotifyControl::kContinue;
    }
} equipWatch;

// The casting blocks match on actor keywords only, so they outrank every weapon block without actor keywords, the
// 1st-person weapon graphs included: a hand keyword is on only while that hand holds a castable spell and the right
// hand holds no weapon (so never while dual wielding).
void UpdateHandKeywords(RE::Actor& actor)
{
    RE::BGSKeyword* keywords[2]{ handKeywords[0].load(), handKeywords[1].load() };
    if (!keywords[0] && !keywords[1]) return;
    // Nothing castable, no keyword of ours on any actor and this one already checked: want == have == 0.
    if (keywordMasks.empty() && !Castable(actor.selectedSpell[0]) && !Castable(actor.selectedSpell[1]) && keywordChecked.contains(&actor)) return;
    const auto found = keywordMasks.find(&actor);
    std::uint8_t have = found == keywordMasks.end() ? 0 : found->second;
    if (keywordChecked.insert(&actor).second) {
        // The keyword overrides are saved with the ref: one this session did not add is removed below.
        for (unsigned hand = 0; hand < 2; ++hand)
            if (keywords[hand] && actor.HasKeyword(keywords[hand])) have |= 1U << hand;
    }
    std::uint8_t want = 0;
    if ((Castable(actor.selectedSpell[0]) || Castable(actor.selectedSpell[1])) && BareRightHand(actor)) {
        for (unsigned hand = 0; hand < 2; ++hand)
            if (keywords[hand] && Castable(actor.selectedSpell[hand])) want |= 1U << hand;
    }
    if (want == have) return;
    for (unsigned hand = 0; hand < 2; ++hand) {
        const auto bit = static_cast<std::uint8_t>(1U << hand);
        if ((want & bit) && !(have & bit)) actor.AddKeyword(keywords[hand]);
        else if (!(want & bit) && (have & bit)) actor.RemoveKeyword(keywords[hand]);
    }
    if (want) keywordMasks[&actor] = want;
    else keywordMasks.erase(&actor);
    // Keyword changes alone do not swap the subgraph.
    const bool requested = actor.currentProcess && actor.currentProcess->RequestLoadAnimationsForWeaponChange(actor);
    spdlog::debug("hand casting: {:08X} hand keywords {:#x} -> {:#x}; RequestLoadAnimationsForWeaponChange -> {}", actor.GetFormID(), have,
        want, requested);
}

bool IsDualCasting(Caster* caster)
{
    static REL::Relocation<bool (*)(Caster*)> call{ ids::HandCasting::GetIsDualCasting };
    return call(caster);
}

struct SentStep {
    std::int32_t state;
    const char* hand;
    float waited{};
};
std::unordered_map<Caster*, SentStep> sentSteps;

// B21MAG_<step><Left|Right|Dual>; true when the graph took it.
bool SendStep(RE::Actor& actor, const char* step, const char* hand)
{
    return actor.NotifyAnimationGraphImpl(RE::BSFixedString(std::format("B21MAG_{}{}", step, hand).c_str()));
}

bool PlayBridgeHand(RE::Actor& actor, unsigned source)
{
    const auto* bridge = FusionFramework_GetAnimationBridgeAPI();
    return FUSIONAB_HAS(bridge, PlayHandRole) && bridge->PlayHandRole(&actor, static_cast<int>(source), FUSIONAB_HAND_START);
}

void Update(RE::Actor* actor, float delta)
{
    const bool player = actor == RE::PlayerCharacter::GetSingleton();
    // A save can hold a spell beside a shield.
    if (player && Castable(actor->selectedSpell[0]) && LeftHandTaken(*actor)) F4SE::GetTaskInterface()->AddTask(&FreeLeftHand);
    UpdateHandKeywords(*actor);
    std::optional<bool> graph;
    for (unsigned source = 0; source < 3; ++source) {
        auto* caster = reinterpret_cast<Caster*>(actor->magicCasters[source]);
        if (!caster) continue;
        auto& layout = Layout(caster);
        auto* spell = layout.currentSpell;
        if (!spell || layout.state < kRequest || layout.state > kFindTargets || Managed(caster)) {
            if (layout.state == 0) AwaitClip(caster, kFindTargets + 1, 0.0F);  // drops a finished cast's entry
            if (const auto sent = sentSteps.find(caster); sent != sentSteps.end() && layout.state == 0) {
                SendStep(*actor, "Stop", sent->second.hand);
                sentSteps.erase(sent);
            }
            continue;
        }
        if (!graph) graph = HasMagicGraph(*actor);
        if (*graph) return;
        SeedMagicNode(*actor, caster, source);
        const bool staff = static_cast<int>(spell->GetSpellType()) == kStaffEnchantment;
        // Hand casters drive the human casting graph; a dual cast runs on the left caster.
        const char* hand = source == 2 ? nullptr : IsDualCasting(caster) ? "Dual" : source == 0 ? "Left" : "Right";
        // A held spell stays in its concentration loop until the cast ends (Stop): the ready and release clips are a
        // charged spell's.
        const bool concentration = static_cast<int>(spell->GetCastingType()) == kConcentration;
        const auto step = [&](std::int32_t state, const char* name) {
            const auto [sent, added] = sentSteps.try_emplace(caster, SentStep{ 0, hand });
            if (!added && sent->second.state == state) return false;
            sent->second = { state, hand };
            return SendStep(*actor, name, hand);
        };
        switch (layout.state) {
        case kRequest:
            AwaitClip(caster, kRequest, 0.0F);
            if (hand) step(kRequest, concentration ? "Concentration" : "Charge");
            if (PlayBridgeHand(*actor, source)) {
                const std::scoped_lock lock(clipMutex);
                clipCasts[caster] = kClipReleaseTimeout;
            }
            StartCharge(caster);
            break;
        case kReady:
            if (hand && !concentration) step(kReady, "Ready");
            // The player's button release starts a hand cast (HandleMagicEvent), and a fighting NPC's combat AI its own once
            // it has a clear shot. Nothing does for the voice or for a package's cast, which a fighting NPC can have too.
            if (source == 2 || (!player && (concentration || !actor->IsInCombat() || (sentSteps[caster].waited += delta) > kAiReleaseTimeout)))
                StartCast(caster);
            break;
        case kCast:
            // A graph that takes the release plays the cast clip, whose MLh/MRh_SpellFire_Event reaches FO4's own
            // SpellFire handler, which releases the caster; releasing here as well would cast twice. Same fallback as
            // bridged clips.
            if (hand && !concentration && step(kCast, "Release")) {
                const std::scoped_lock lock(clipMutex);
                clipCasts.try_emplace(caster, kClipReleaseTimeout);
            }
            if (AwaitClip(caster, kCast, delta)) break;
            if (!ReleaseCast(caster)) InterruptCast(caster);
            else if (staff) StoreStaffCharge(*actor, spell, source);
            break;
        case kFindTargets:  // a concentration staff spends charge every frame
            if (staff) StoreStaffCharge(*actor, spell, source);
            break;
        default:
            break;
        }
    }
}

// The engine asks for the node again after every first/third person switch (ActorMagicCaster::SwitchCastingNode) and
// re-attaches the player's casting art to the answer: with no node it crashed there.
RE::NiNode* Fo4MagicNode(Caster* caster)
{
    auto& layout = Layout(caster);
    if (!leftHand || !layout.actor || layout.source < 0 || layout.source > 2) return nullptr;  // leftHand: hand casting active
    SeedMagicNode(*layout.actor, caster, static_cast<unsigned>(layout.source));
    return layout.magicNode;
}

// The only detour on this function (a second one fails): the caster owners' nodes, the engine's, then the FO4 hand.
RE::NiNode* MagicNode(Caster* caster)
{
    for (const auto& owner : Owners())
        if (auto* node = owner.magicNode ? owner.magicNode(caster) : nullptr) return node;
    auto* node = originalMagicNode(caster);
    return node ? node : Fo4MagicNode(caster);
}

fusionframework::hooks::Hook MagicNodeHook()
{
    return { ids::HandCasting::GetMagicNode, reinterpret_cast<void*>(&MagicNode), reinterpret_cast<void**>(&originalMagicNode) };
}

// FO4 queues the press for a melee attack before it looks at the hand's spell and, with no hand spells of its own,
// never drops the queue on the spell path: AttackBlockHandler::PerFrameUpdate then swung a punch alongside the cast.
void RightAttack(RE::AttackBlockHandler* handler, const RE::ButtonEvent* event)
{
    originalRightAttack(handler, event);
    const auto* player = RE::PlayerCharacter::GetSingleton();
    if (player && Castable(player->selectedSpell[1])) handler->rightAttackQueued = false;
}

// The event name each mouse button's press went on as, kept until its release: a press and its release under two
// names would leave a hand charging when a spell comes or goes in between.
std::string_view mouseAttack[2];

// AttackBlockHandler's button event, before it tells PrimaryAttack (the right hand) from SecondaryAttack (the left).
// Renames a mouse press by its button; B21_DualWield's handler after it dispatches by the name it gets.
bool AttackEvent(void*, RE::ButtonEvent& event)
{
    const auto button = static_cast<std::size_t>(event.idCode);
    if (event.device != RE::INPUT_DEVICE::kMouse || button >= std::size(mouseAttack)) return false;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (event.QJustPressed())
        mouseAttack[button] =
            player && rules::SpellsSplitMouse(BareRightHand(*player), Castable(player->selectedSpell[0]), Castable(player->selectedSpell[1]))
                ? rules::MouseAttack(event.idCode, event.strUserEvent.c_str(), fusionframework::input::MouseButtonsSwapped())
                : std::string_view{};
    const auto name = mouseAttack[button];
    if (name.empty()) return false;
    if (event.value == 0.0F) mouseAttack[button] = {};
    // FusionFramework puts the name back once the engine is done.
    event.strUserEvent = RE::BSFixedString(name.data());
    return false;
}

// As guns do from the muzzle: Projectile::SetOriginAndDirection.
void AimFromHand(RE::PlayerCharacter& player, const RE::NiNode& hand, RE::ProjectileLaunchData& data)
{
    data.origin = hand.world.translate;
    // PlayerCamera::GetCameraPosition adds the player's position to 1st-person points the same way.
    const RE::NiAVObject* firstPerson = player.Get3D(true);
    for (const RE::NiAVObject* at = &hand; at && firstPerson; at = at->parent) {
        if (at != firstPerson) continue;
        data.origin += player.GetPosition();
        break;
    }
    const auto* camera = RE::PlayerCamera::GetSingleton()->cameraRoot.get();
    if (!camera) return;
    const auto toAim = player.bulletAutoAim - data.origin;
    const auto& forward = camera->world.rotate.entry[1];
    if (toAim.x * forward.x + toAim.y * forward.y + toAim.z * forward.z <= 0.0F) return;
    const auto angles = rules::AnglesAlong(toAim.x, toAim.y, toAim.z);
    data.zAngle = angles.heading;
    data.xAngle = angles.pitch;
}

// The middle of an actor's body. The player's 1st-person 3D is built around the world origin, so they are measured from
// their feet.
std::optional<RE::NiPoint3> Middle(const RE::Actor& actor)
{
    if (&actor == RE::PlayerCharacter::GetSingleton()) return actor.GetPosition() + RE::NiPoint3(0.0F, 0.0F, actor.GetCurrentEyeLevel() * 0.5F);
    const auto* body = actor.Get3D();
    return body ? std::optional(body->worldBound.center) : std::nullopt;
}

// The engine launches a spell along the caster's aim angles and then moves it to the magic node
// (Projectile::Do3DLoaded), so from the player's hand it flies parallel to the crosshair line and from the
// 1st-person hand, whose skeleton is built around the world origin, it leaves the cell. The voice is seeded with the
// 1st-person camera node, so a 1st-person shout starts near the world origin too (no effect, nothing pushed).
// An NPC's is aimed from the middle of its body: it passed a near target by the hand's distance from there. Its voice is
// not aimed at all, because the combat AI knows no shouts: a dragon's fireball left level and flew over its target.
void* Launch(void* result, const RE::ProjectileLaunchData& data)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* actor = data.shooter ? data.shooter->As<RE::Actor>() : nullptr;
    const auto source = static_cast<std::int32_t>(data.castingSource);
    auto* caster = player && actor && data.spell && !data.useOrigin && source >= 0 && source <= 2
        ? reinterpret_cast<Caster*>(actor->magicCasters[source])
        : nullptr;
    const auto* hand = caster ? Layout(caster).magicNode : nullptr;
    if (!hand) return originalLaunch(result, data);
    auto aimed = data;
    if (actor == player) {
        aimed.useOrigin = true;
        AimFromHand(*player, *hand, aimed);
    } else if (const auto target = actor->currentCombatTarget.get()) {
        const auto offset = hand->world.translate - data.origin;
        const auto middle = source == 2 ? Middle(*target) : std::nullopt;
        const auto toTarget = middle.value_or(RE::NiPoint3{}) - hand->world.translate;
        const auto angles = middle ? rules::AnglesAlong(toTarget.x, toTarget.y, toTarget.z)
                                   : rules::AnglesFromHand({ data.zAngle, data.xAngle }, target->GetPosition().GetDistance(data.origin), offset.x, offset.y, offset.z);
        aimed.zAngle = angles.heading;
        aimed.xAngle = angles.pitch;
    }
    return originalLaunch(result, aimed);
}

const RE::NiNode* CastingNode(RE::Actor& actor, const RE::ProjectileLaunchData& data, std::initializer_list<unsigned> sources)
{
    const auto launches = [&](const RE::EffectItem* effect) {
        return effect && effect->effectSetting && effect->effectSetting->data.projectileBase == data.projectileBase;
    };
    for (const unsigned source : sources) {
        auto* caster = reinterpret_cast<Caster*>(actor.magicCasters[source]);
        const auto* spell = caster ? Layout(caster).currentSpell : nullptr;
        const auto* node = caster ? Layout(caster).magicNode : nullptr;
        if (spell && node && std::ranges::any_of(spell->listOfEffects, launches)) return node;
    }
    return nullptr;
}

// The gun routine asks a fighting NPC's combat controller for the aim point filed under its weapon. A spell's is filed
// under the spell (MagicCaster::FireProjectileFromSource), so for a spell it finds none and fails with the angles
// left at 0. A held flame, re-aimed every frame, then points due north whatever its caster faces (dragon breath).
// shortcut: aims at the middle of the combat target, not at the spell's own aim point, which also knows where a
// hidden target was last seen; look that up (CombatController::GetAimLocation under the spell's owner id) when a
// mage's flame follows a player it cannot see.
bool AimAtTarget(RE::ProjectileLaunchData& data)
{
    auto* actor = data.shooter ? data.shooter->As<RE::Actor>() : nullptr;
    if (!actor || data.fromWeapon.object || !data.projectileBase) return false;
    const auto target = actor->currentCombatTarget.get();
    const auto middle = target ? Middle(*target) : std::nullopt;
    if (!middle) return false;
    if (const auto* node = CastingNode(*actor, data, { 1U, 0U, 2U })) data.origin = node->world.translate;
    const auto toTarget = *middle - data.origin;
    const auto angles = rules::AnglesAlong(toTarget.x, toTarget.y, toTarget.z);
    data.zAngle = angles.heading;
    data.xAngle = angles.pitch;
    static std::atomic_flag logged;
    if (!logged.test_and_set())
        spdlog::info("hand casting: the engine had no aim point for {:08X}'s spell; aimed at its target {:08X} (logged once)", actor->formID, target->formID);
    return true;
}

// A held flame or beam is re-aimed every frame by the gun routine, which measures from the weapon bone while the
// projectile sits at the casting hand: at close range it points well beside the crosshair.
// shortcut: both hands holding the same spell aim from the right hand; tell the two projectiles apart when that shows.
bool Aim(RE::ProjectileLaunchData& data, bool aimed)
{
    if (!aimed) return AimAtTarget(data);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || data.shooter != player || data.fromWeapon.object || !data.projectileBase) return true;
    if (const auto* hand = CastingNode(*player, data, { 1U, 0U, 2U })) AimFromHand(*player, *hand, data);
    return true;
}

}  // namespace

bool Activate()
{
    enum class State { kIdle, kRunning, kOff };
    static State state{};
    if (state != State::kIdle) return state == State::kRunning;
    state = State::kOff;
    if (!FrameworkToml().Load().GetBool("HandCasting", "bEnabled", true)) {
        spdlog::info("hand casting: off ([HandCasting] bEnabled)");
        return false;
    }
    leftHand = forms::LookupForm<RE::BGSEquipSlot>(0x013F43, "Fallout4.esm");
    rightHand = forms::LookupForm<RE::BGSEquipSlot>(0x013F42, "Fallout4.esm");
    eitherHand = forms::LookupForm<RE::BGSEquipSlot>(0x013F44, "Fallout4.esm");
    bothHands = forms::LookupForm<RE::BGSEquipSlot>(0x013F45, "Fallout4.esm");
    if (!leftHand) {
        spdlog::error("hand casting: Fallout4.esm LeftHand equip slot missing; inactive");
        return false;
    }
    std::vector<fusionframework::hooks::Hook> hooks{
        { ids::HandCasting::SourceActionDoAction, reinterpret_cast<void*>(&DoAction), reinterpret_cast<void**>(&originalDoAction) },
        { ids::HandCasting::CanCast, reinterpret_cast<void*>(&CanCast), reinterpret_cast<void**>(&originalCanCast) },
        { ids::HandCasting::VerifyEquippedItems, reinterpret_cast<void*>(&VerifyEquippedItems), reinterpret_cast<void**>(&originalVerifyEquippedItems) },
        { ids::HandCasting::CastingSourceForSlot, reinterpret_cast<void*>(&SourceForSlot), reinterpret_cast<void**>(&originalSourceForSlot) },
        { ids::HandCasting::EquipSpell, reinterpret_cast<void*>(&EquipSpell), reinterpret_cast<void**>(&originalEquipSpell) },
        { ids::HandCasting::MagicEquipSlot, reinterpret_cast<void*>(&EquipSlot), reinterpret_cast<void**>(&originalEquipSlot) },
        { ids::HandCasting::StrikeEnchantment, reinterpret_cast<void*>(&Strike), reinterpret_cast<void**>(&originalStrike) },
        { ids::HandCasting::HandleRightAttack, reinterpret_cast<void*>(&RightAttack), reinterpret_cast<void**>(&originalRightAttack) },
        { ids::HandCasting::LaunchProjectile, reinterpret_cast<void*>(&Launch), reinterpret_cast<void**>(&originalLaunch) },
    };
    if (!originalMagicNode) hooks.push_back(MagicNodeHook());  // a caster owner may have installed it
    if (!fusionframework::hooks::Install(hooks, "hand casting")) {
        leftHand = nullptr;
        return false;
    }
    if (!firelocation::Provide(100, &SpellFireLocation))
        spdlog::error("hand casting: fire location hook failed; NPCs hold back aimed spells");
    // Ahead of Tales' real-time VATS steering (100), which turns the shot after it leaves the hand.
    if (!fusionframework::projectiles::AfterAim(0, &Aim))
        spdlog::error("hand casting: projectile aim hook failed; held flames and beams aim from the weapon bone");
    // Ahead of B21_DualWield (100), which dispatches by the renamed event.
    if (!fusionframework::input::AddButtonHandler(fusionframework::input::Button::kAttackBlock, 0, &AttackEvent))
        spdlog::error("hand casting: attack button hook failed; mouse buttons keep the engine's hands");
    RE::TESEquipEvent::GetEventSource()->RegisterSink(&equipWatch);
    fusionframework::actors::OnUpdate(&Update);
    if (!fusionframework::actors::Install()) {
        spdlog::error("hand casting: actor update hook failed; casters are not driven");
        return false;
    }
    state = State::kRunning;
    spdlog::info("hand casting: graphless casters driven, left-hand spells, item charge");
    return true;
}

void CastStaff(RE::Actor& actor, const RE::TESObjectWEAP& staff)
{
    RE::MagicItem* spell = staff.formEnchanting;
    auto* caster = spell ? actor.GetMagicCaster(static_cast<RE::MagicSystem::CastingSource>(1)) : nullptr;  // right hand
    // The immediate cast replaces the caster's current spell, so a cast the caster pipeline runs keeps the caster.
    if (!caster || Layout(caster).state != 0) return;
    auto* charge = RE::ActorValue::GetSingleton()->rightItemCharge;
    static REL::Relocation<float (*)(const RE::MagicItem*, RE::Actor*)> costOf{ ids::Magic::MagicItemGetCost };
    const float cost = std::floor(costOf(spell, &actor));
    if (cost > 0.0F && (!charge || actor.GetActorValue(*charge) < cost)) {
        spdlog::debug("hand casting: {:08X}'s staff {:08X} is out of charge", actor.GetFormID(), staff.GetFormID());
        return;
    }
    const auto target = actor.currentCombatTarget.get();
    static REL::Relocation<void (*)(Caster*, RE::TESObjectREFR*)> aimAt{ ids::HandCasting::SetDesiredTarget };
    static REL::Relocation<void (*)(Caster*, RE::MagicItem*, bool, RE::TESObjectREFR*, float, bool, float, RE::Actor*)> cast{
        ids::HandCasting::CastSpellImmediate };
    static REL::Relocation<void (*)(Caster*, RE::MagicItem*)> prepareSounds{ ids::HandCasting::PrepareCastingSounds };
    static REL::Relocation<void (*)(Caster*, RE::MagicItem*)> playRelease{ ids::HandCasting::PlayReleaseSound };
    aimAt(caster, target.get());  // null clears the last cast's target: straight ahead
    cast(caster, spell, false, target.get(), 1.0F, false, 0.0F, &actor);
    // The immediate cast plays nothing, and an actor caster prepares sounds only for a selected spell: the release sound
    // as NonActorMagicCaster::CastSpellImmediate plays it. shortcut: the right caster's sounds stay the staff's until the
    // actor selects a spell or loads; re-prepare them if a creature ever hand-casts a selected right-hand spell after.
    prepareSounds(caster, spell);
    playRelease(caster, spell);
    if (cost <= 0.0F) return;
    actor.ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *charge, -cost);
    StoreStaffCharge(actor, spell, 1);
}

bool Register(RE::BGSKeyword* leftKeyword, RE::BGSKeyword* rightKeyword)
{
    handKeywords[0] = leftKeyword;
    handKeywords[1] = rightKeyword;
    spdlog::info("hand casting: consumer registered; casting graph keywords {}", leftKeyword && rightKeyword ? "found" : "absent");
    return Activate();
}

void AddCasterOwner(const CasterOwner& owner)
{
    const auto count = ownerCount.load();
    if (count == owners.size()) return spdlog::error("hand casting: caster owner rejected (at most {})", owners.size());
    owners[count] = owner;
    ownerCount.store(count + 1, std::memory_order_release);
    if (owner.magicNode && !originalMagicNode && !fusionframework::hooks::Install(MagicNodeHook(), "caster magic node"))
        spdlog::error("hand casting: ActorMagicCaster::GetMagicNode detour failed; caster owners' magic nodes unused");
}

void Reset()
{
    {
        const std::scoped_lock lock(clipMutex);
        clipCasts.clear();
    }
    keywordMasks.clear();
    keywordChecked.clear();
    sentSteps.clear();
}

void SeedVoiceNode(RE::Actor& actor)
{
    if (auto* caster = reinterpret_cast<Caster*>(actor.magicCasters[2])) SeedMagicNode(actor, caster, 2, true);
}

}  // namespace fusionframework::tes::hands
