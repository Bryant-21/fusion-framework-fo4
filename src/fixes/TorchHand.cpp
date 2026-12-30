#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "TorchHand.h"

// Fallout 4 has no light anyone can carry, so what it kept of Skyrim's torches no longer works. A converted plugin's people
// carry them: the next rebuild of a body crashes the game, or the torch has no model.
namespace fusionfixes::torchhand {
namespace {
using DesiredSlotFn = const RE::BGSEquipSlot* (*)(RE::ActorEquipManager*, RE::Actor*, const RE::BGSObjectInstance*);
DesiredSlotFn originalDesiredSlot{};

// When the caller names no hand, the game picks one here for weapons, spells and shields but not for lights. The torch
// then counts as held in the left hand while its model is looked for in the right one and never attached.
const RE::BGSEquipSlot* DesiredSlot(RE::ActorEquipManager* manager, RE::Actor* actor, const RE::BGSObjectInstance* item)
{
    if (auto* light = item->object->As<RE::TESObjectLIGH>()) return light->GetEquipSlot(nullptr);
    return originalDesiredSlot(manager, actor, item);
}

using SetTimerFn = void (*)(RE::TESObjectREFR*, float);
SetTimerFn originalSetTimer{};

// The timer goes to the first torch of the pile, not to the lit one. That splits the pile, and a torch taken off in the
// Pip-Boy stays marked as worn.
void SetTimer(RE::TESObjectREFR*, float) {}
}

void Install()
{
    // A light's own slot comes from this setting. The game looks for its record by name, "Light Equip Slot", but
    // Fallout4.esm calls it "LightEquipSlot", so the setting stays empty.
    auto* setting = RE::TESForm::GetFormByEditorID<RE::BGSDefaultObject>("Light Equip Slot");
    auto* leftHand = RE::TESForm::GetFormByID<RE::BGSEquipSlot>(0x013F43);
    if (!setting || !leftHand) {
        spdlog::warn("torch hand: {} not found; unchanged", setting ? "the left hand" : "the setting");
        return;
    }
    if (!setting->form) setting->form = leftHand;
    using fusionframework::hooks::Hook;
    using namespace fusionframework::ids::TorchHand;
    const std::array hooks{ Hook{ GetDesiredEquipSlot, reinterpret_cast<void*>(&DesiredSlot), reinterpret_cast<void**>(&originalDesiredSlot) },
        Hook{ SetTorchTimer, reinterpret_cast<void*>(&SetTimer), reinterpret_cast<void**>(&originalSetTimer) } };
    if (!fusionframework::hooks::Install(hooks, "torch hand")) return;
    // Without a timer the game takes the player's torch for burnt out at once; a negative time never burns out.
    for (auto* light : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectLIGH>())
        if (light && light->data.flags.any(RE::OBJ_LIGH::Flag::kCanBeCarried)) light->data.time = -1;
    spdlog::info("torch hand: torches go in the left hand");
}
}
