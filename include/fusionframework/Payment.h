#pragma once
// Prices based on the item itself, and paying in caps: B21_CND's repairs and B21_ItemLevels' upgrades. Components are
// spent through Components.h. Header-only, so a plugin needs no newer FusionFramework.dll for it. Game thread.
#include "fusionframework/FormLookup.h"

#include <RE/Fallout.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fusionframework::payment {

namespace detail {
inline const std::unordered_multimap<const void*, RE::BGSConstructibleObject*>& RecipesByCreatedItem()
{
    static std::unordered_multimap<const void*, RE::BGSConstructibleObject*> index;
    static std::once_flag once;
    std::call_once(once, [] {
        if (auto* data = RE::TESDataHandler::GetSingleton())
            for (auto* recipe : data->GetFormArray<RE::BGSConstructibleObject>())
                if (recipe && recipe->createdItem) index.emplace(recipe->createdItem, recipe);
    });
    return index;
}
}

// What the attached mods (OMOD form ids) cost to craft, added up: each one's cheapest recipe, its own before its loose
// mod's. Empty when none has a recipe. kGameDataReady or later.
inline std::map<RE::BGSComponent*, double> AttachmentMaterials(const std::vector<std::uint32_t>& attachments)
{
    std::map<RE::BGSComponent*, double> materials;
    if (!RE::TESDataHandler::GetSingleton()) return materials;
    const auto& recipes = detail::RecipesByCreatedItem();
    std::unordered_set<std::uint32_t> seen;
    for (const auto id : attachments) {
        if (!seen.insert(id).second) continue;
        auto* mod = RE::TESForm::GetFormByID<RE::BGSMod::Attachment::Mod>(id);
        if (!mod || mod->IsDeleted()) continue;
        auto* loose = mod->GetLooseMod();
        RE::BGSConstructibleObject* best{};
        double bestCost{};
        const auto consider = [&](RE::BGSConstructibleObject* recipe) {
            if (!recipe || recipe->IsDeleted() || !recipe->createdItem || !recipe->requiredItems ||
                (recipe->createdItem != mod && recipe->createdItem != loose)) return;
            double cost{};
            for (const auto& ingredient : *recipe->requiredItems)
                if (ingredient.first && ingredient.first->As<RE::BGSComponent>()) cost += ingredient.second.i;
            cost /= std::max<std::uint16_t>(1, recipe->data.numConstructed);
            if (cost <= 0) return;
            const bool direct = recipe->createdItem == mod;
            const bool bestDirect = best && best->createdItem == mod;
            if (!best || (direct && !bestDirect) || (direct == bestDirect &&
                (cost < bestCost || (cost == bestCost && recipe->GetFormID() < best->GetFormID())))) {
                best = recipe;
                bestCost = cost;
            }
        };
        for (auto [it, end] = recipes.equal_range(mod); it != end; ++it) consider(it->second);
        if (loose)
            for (auto [it, end] = recipes.equal_range(loose); it != end; ++it) consider(it->second);
        if (!best) continue;
        const double output = std::max<std::uint16_t>(1, best->data.numConstructed);
        for (const auto& ingredient : *best->requiredItems)
            if (auto* component = ingredient.first ? ingredient.first->As<RE::BGSComponent>() : nullptr)
                materials[component] += ingredient.second.i / output;
    }
    return materials;
}

inline RE::TESObjectMISC* Caps() { return forms::LookupForm<RE::TESObjectMISC>(0x00000F, "Fallout4.esm"); }  // Caps001

inline std::uint32_t PlayerCaps()
{
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const auto* caps = Caps();
    if (!player || !caps || !player->inventoryList) return 0;
    RE::BSAutoReadLock lock{player->inventoryList->rwLock};
    for (const auto& entry : player->inventoryList->data)
        if (entry.object == caps) return entry.GetCount();
    return 0;
}

inline std::string CapsName()
{
    const auto* caps = Caps();
    const auto name = caps ? RE::TESFullName::GetFullName(*caps) : std::string_view{};
    return name.empty() ? "Caps" : std::string(name);
}

// Takes `amount` caps, then calls `write`; gives them back when it returns false. False when nothing was bought.
template <class Write>
bool PayCaps(std::uint32_t amount, Write&& write)
{
    if (!amount) return write();
    auto* player = RE::PlayerCharacter::GetSingleton();
    auto* caps = Caps();
    if (!player || !caps) return false;
    const auto before = PlayerCaps();
    if (before < amount) return false;
    RE::TESObjectREFR::RemoveItemData removal{caps, static_cast<std::int32_t>(amount)};
    player->RemoveItem(removal);
    const auto taken = before - std::min(before, PlayerCaps());
    if (taken == amount && write()) return true;
    if (taken) player->AddObjectToContainer(caps, nullptr, static_cast<std::int32_t>(taken), nullptr, RE::ITEM_REMOVE_REASON::kNone);
    return false;
}

}  // namespace fusionframework::payment
