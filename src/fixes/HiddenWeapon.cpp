#include "fusionframework/Game.h"
#include "HiddenWeapon.h"

#include "HiddenWeaponRules.h"
#include "fusionframework/LeftHandRules.h"
#include "fusionframework/PlayerUpdate.h"

#include <unordered_map>

namespace fusionfixes::hiddenweapon {
namespace {
// Every equip hides the weapon until the draw animation shows it again. Longer than any draw: only a lost one takes this.
constexpr float kLostDraw = 3.0F;
constexpr float kInterval = 0.5F;

struct Change {
    std::uint32_t state{};
    float since{};
    bool asked{};
};
using HiddenSince = std::unordered_map<std::uint32_t, float>;
using Changes = std::unordered_map<std::uint32_t, Change>;

bool Hidden(const RE::Actor& actor)
{
    const auto* data = actor.currentProcess ? actor.currentProcess->middleHigh : nullptr;
    return data && fusionframework::lefthand::StuckSwitchCull(std::to_underlying(actor.weaponState), static_cast<std::uint8_t>(data->weaponCullCounter));
}

void CheckHidden(RE::Actor& actor, float now, const HiddenSince& hidden, HiddenSince& still)
{
    if (!Hidden(actor)) return;
    const auto found = hidden.find(actor.GetFormID());
    const auto since = found == hidden.end() ? now : found->second;
    if (now - since < kLostDraw) still.emplace(actor.GetFormID(), since);
    else if (actor.currentProcess->SetWeaponBonesCulled(actor, false, RE::WEAPON_CULL_TYPE::kWeaponSwitch))
        spdlog::info("hidden weapon: {:08X} had a drawn weapon that a switch left invisible; shown", actor.GetFormID());
}

// Drawing and sheathing end with an event of the animation. If something cuts it short, the event never comes and the
// actor can neither change weapons nor leave power armor.
void CheckUnfinished(RE::Actor& actor, float now, const Changes& changes, Changes& still)
{
    const auto state = std::to_underlying(actor.weaponState);
    const auto found = changes.find(actor.GetFormID());
    auto change = found == changes.end() ? Change{ state, now } : found->second;
    const bool draw = Drawing(state);
    switch (NextStep(state, change.state, now - change.since, change.asked)) {
    case Step::kForget:
        return;
    case Step::kRestart:
        change = { state, now, change.asked && Drawing(change.state) == draw };
        break;
    case Step::kWait:
        break;
    case Step::kAskAgain:
        spdlog::info("weapon change: {:08X} did not finish {}; asked again", actor.GetFormID(), draw ? "drawing" : "sheathing");
        actor.SetWeaponState(draw ? RE::WEAPON_STATE::kWantToDraw : RE::WEAPON_STATE::kWantToSheathe);
        change = { state, now, true };
        break;
    case Step::kFinish:
        spdlog::info("weapon change: {:08X} did not finish {} twice; finished", actor.GetFormID(), draw ? "drawing" : "sheathing");
        if (actor.currentProcess) actor.currentProcess->SetWeaponBonesCulled(actor, !draw, RE::WEAPON_CULL_TYPE::kWeaponSwitch);
        actor.SetWeaponMagicDrawn(draw);
        return;
    }
    still.emplace(actor.GetFormID(), change);
}

void Update(RE::PlayerCharacter* player, float delta)
{
    static float now{}, next{};
    static HiddenSince hidden;
    static Changes changes;
    now += delta;
    if (now < next) return;
    next = now + kInterval;
    HiddenSince stillHidden;
    Changes stillChanging;
    const auto check = [&](RE::Actor& actor) {
        CheckHidden(actor, now, hidden, stillHidden);
        if (!actor.IsDead(true)) CheckUnfinished(actor, now, changes, stillChanging);
    };
    if (player) check(*player);
    if (const auto* lists = RE::ProcessLists::GetSingleton())
        for (const auto& handle : lists->highActorHandles)
            if (const auto actor = handle.get()) check(*actor);
    hidden = std::move(stillHidden);
    changes = std::move(stillChanging);
}
}

void Install()
{
    fusionframework::player::OnUpdate(900, &Update);
}
}
