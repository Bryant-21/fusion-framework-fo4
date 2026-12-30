#include "fusionframework/Game.h"
#include "fusionframework/ContainerNetworks.h"
#include "fusionframework/Hooks.h"
#include "ContainerNetworks.h"
#include "GameIDs.h"

#include <RE/W/WorkbenchMenuBase.h>

#include <algorithm>
#include <unordered_set>

namespace fusionframework::networks {
namespace {
using Build = void (*)(RE::WorkbenchMenuBase*);
using CopyInventory = void (*)(const RE::TESObjectREFR*, RE::TESObjectREFR*, bool, bool);
using AddItem = void (*)(RE::BGSInventoryList*, const RE::BGSInventoryItem&);
Build original{};
AddItem originalAddItem{};
thread_local bool buildingShared{};

// Every recipe input: components are met by junk (MISC), anything else a recipe names directly.
const std::unordered_set<const RE::TESForm*>& RecipeInputs()
{
    static const auto inputs = [] {
        std::unordered_set<const RE::TESForm*> result;
        for (auto* recipe : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSConstructibleObject>()) {
            if (!recipe || !recipe->requiredItems) continue;
            for (const auto& required : *recipe->requiredItems) {
                if (auto* list = required.first ? required.first->As<RE::BGSListForm>() : nullptr)
                    for (const auto* form : list->arrayOfForms) result.insert(form);
                else result.insert(required.first);
            }
        }
        return result;
    }();
    return inputs;
}

// The shared container copies the player's, workshop's and network homes' whole inventories, and each AddItem
// scans the growing list for a matching stack: quadratic, and repeated after every craft. Only inputs count, and aid
// items: another mod may let an open recipe take food no recipe names.
void AddSharedItem(RE::BGSInventoryList* list, const RE::BGSInventoryItem& item)
{
    if (buildingShared && item.object && !item.object->Is(RE::ENUM_FORM_ID::kMISC) && !item.object->Is(RE::ENUM_FORM_ID::kALCH) &&
        !RecipeInputs().contains(item.object)) return;
    originalAddItem(list, item);
}

void BuildSharedContainer(RE::WorkbenchMenuBase* menu)
{
    buildingShared = originalAddItem != nullptr;
    const struct Reset { ~Reset() { buildingShared = false; } } reset;
    original(menu);
    if (!menu || !menu->sharedContainerRef) return;
    for (const auto& source : menu->sharedContainers)
        if (source && NetworkOf(source.get())) NoteBenchSource(source->GetFormID());
    for (const auto network : WorkbenchSources()) {
        auto* home = Home(network);
        if (!home) continue;
        // A bench whose workshop mirrors the network already reads it; adding the home as well would count every component twice.
        const bool present = std::ranges::any_of(menu->sharedContainers,
            [network](const auto& source) { return source && NetworkOf(source.get()) == network; });
        if (present) continue;
        static REL::Relocation<CopyInventory> copy{RE::ID::TESObjectREFR::CopyInventoryList};
        copy(home, menu->sharedContainerRef.get(), false, true);
        // Appended after the player, so crafting spends carried components before networked ones.
        menu->sharedContainers.push_back(RE::NiPointer<RE::TESObjectREFR>(home));
    }
}
}

bool InstallWorkbench()
{
    if (original) return true;
    if (!fusionframework::hooks::Install(
            {ids::Workbench::BuildSharedContainer, reinterpret_cast<void*>(&BuildSharedContainer), reinterpret_cast<void**>(&original)},
            "workbench")) return false;
    spdlog::info("networks: workbench sources are component sources at every crafting bench");
    if (!fusionframework::hooks::Install(
            {ids::Workbench::AddInventoryItem, reinterpret_cast<void*>(&AddSharedItem), reinterpret_cast<void**>(&originalAddItem)},
            "workbench input filter"))
        spdlog::error("networks: shared container input filter unavailable; benches copy whole inventories");
    return true;
}
}
