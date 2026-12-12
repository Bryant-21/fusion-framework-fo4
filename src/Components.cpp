#include "fusionframework/Game.h"
#include "fusionframework/Components.h"

#include "ComponentsRules.h"
#include "GameIDs.h"

#include <atomic>
#include <map>
#include <optional>
#include <unordered_set>

namespace fusionframework::components {
namespace {
using EngineCosts = RE::BSTArray<RE::BSTTuple<RE::TESForm*, RE::BGSTypedFormValuePair::SharedVal>>;
using Scrap = RE::BSScrapArray<RE::BSTTuple<RE::TESBoundObject*, std::uint32_t>>;
using Containers = std::vector<RE::NiPointer<RE::TESObjectREFR>>;
std::atomic_flag spending = ATOMIC_FLAG_INIT;

EngineCosts ToEngine(const std::vector<Cost>& totals)
{
    EngineCosts costs;
    for (const auto& [component, count] : totals)
        costs.emplace_back(component, RE::BGSTypedFormValuePair::SharedVal{.i = count});
    return costs;
}

bool MakePlan(RE::WorkbenchMenuBase& menu, EngineCosts& costs, Scrap& scrap)
{
    menu.UpdateOptimizedAutoBuildInv();
    using Function = bool (*)(RE::WorkbenchMenuBase*, EngineCosts*, const RE::BGSInventoryList&, Scrap&);
    static REL::Relocation<Function> generate{ids::Components::GenerateBestRecipe};
    // Failure can leave a partial plan; callers must never consume that output.
    return generate(&menu, &costs, menu.optimizedAutoBuildInv, scrap) && !scrap.empty();
}

struct Removal {
    RE::NiPointer<RE::TESObjectREFR> owner;
    RE::TESObjectMISC* object{};
    RE::BSTSmartPointer<RE::BGSInventoryItem::Stack> stack;
    RE::BSTSmartPointer<RE::ExtraDataList> originalExtra;
    RE::BSTSmartPointer<RE::ExtraDataList> refundExtra;
    std::uint32_t stackCount{};
    std::uint32_t count{};
    std::uint32_t removed{};
};

void InitializeInventory(RE::TESObjectREFR& owner)
{
    if (owner.inventoryList) return;
    auto* base = owner.GetObjectReference();
    if (!base) return;
    if (auto* container = base->As<RE::TESObjectCONT>()) owner.CreateInventoryList(container);
    else if (auto* furniture = base->As<RE::TESFurniture>())
        if (auto* storage = furniture->GetContainer()) owner.CreateInventoryList(storage);
}

Containers InventorySources(RE::WorkbenchMenuBase& menu)
{
    Containers containers;
    std::unordered_set<RE::TESObjectREFR*> seen;
    for (const auto& owner : menu.sharedContainers)
        if (owner && seen.insert(owner.get()).second) containers.push_back(owner);
    return containers;
}

bool PrepareRemovals(const Containers& containers, const Scrap& scrap, std::vector<Removal>& removals)
{
    if (std::ranges::none_of(containers, [](const auto& owner) {
        return owner.get() == RE::PlayerCharacter::GetSingleton();
    })) return false;
    std::map<RE::TESObjectMISC*, std::uint64_t> required;
    for (const auto& entry : scrap) {
        auto* object = entry.first ? entry.first->As<RE::TESObjectMISC>() : nullptr;
        if (!object || !entry.second || !object->componentData) return false;
        required[object] += entry.second;
    }
    for (const auto& [object, count] : required) {
        if (count > std::numeric_limits<std::int32_t>::max()) return false;
        auto needed = static_cast<std::uint32_t>(count);
        for (const auto& owner : containers) {
            InitializeInventory(*owner);
            if (!owner->inventoryList) continue;
            RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
            for (auto& item : owner->inventoryList->data) {
                if (item.object != object) continue;
                std::uint32_t index{};
                for (auto* stack = item.stackData.get(); stack && needed; stack = stack->nextStack.get(), ++index) {
                    if (!stack->count || item.IsQuestObject(index)) continue;
                    Removal removal;
                    removal.owner = owner;
                    removal.object = object;
                    removal.stack.reset(stack);
                    removal.originalExtra = stack->extra;
                    removal.stackCount = stack->count;
                    removal.count = std::min(needed, stack->count);
                    if (stack->extra) {
                        removal.refundExtra.reset(new RE::ExtraDataList());
                        removal.refundExtra->CopyList(stack->extra.get());
                    }
                    needed -= removal.count;
                    removals.push_back(std::move(removal));
                }
            }
            if (!needed) break;
        }
        if (needed) return false;
    }
    return !removals.empty();
}

std::optional<std::uint32_t> CurrentIndex(const Removal& removal)
{
    if (!removal.owner->inventoryList) return std::nullopt;
    RE::BSAutoReadLock lock{removal.owner->inventoryList->rwLock};
    for (auto& item : removal.owner->inventoryList->data) {
        if (item.object != removal.object) continue;
        std::uint32_t index{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
            if (stack == removal.stack.get() && stack->count == removal.stackCount &&
                stack->extra == removal.originalExtra && !item.IsQuestObject(index)) return index;
        }
    }
    return std::nullopt;
}

std::uint32_t Count(RE::TESObjectREFR& owner, RE::TESForm* object)
{
    std::uint32_t count{};
    owner.GetItemCount(count, object, true);
    return count;
}

std::uint64_t Count(const Containers& containers, RE::TESForm* object)
{
    std::uint64_t count{};
    for (const auto& owner : containers) count += Count(*owner, object);
    return count;
}

bool Refund(std::vector<Removal>& removals)
{
    bool restored = true;
    for (auto it = removals.rbegin(); it != removals.rend(); ++it) {
        if (!it->removed) continue;
        const auto before = Count(*it->owner, it->object);
        it->owner->AddObjectToContainer(it->object, it->refundExtra, static_cast<std::int32_t>(it->removed),
            nullptr, RE::ITEM_REMOVE_REASON::kNone);
        restored &= Count(*it->owner, it->object) == static_cast<std::uint64_t>(before) + it->removed;
    }
    if (!restored) spdlog::error("components: a refund did not restore everything that was taken");
    return restored;
}

bool Reserve(std::vector<Removal>& removals)
{
    for (const auto& removal : removals) if (!CurrentIndex(removal)) return false;
    for (auto& removal : removals) {
        const auto index = CurrentIndex(removal);
        if (!index) return false;
        const auto before = Count(*removal.owner, removal.object);
        RE::TESObjectREFR::RemoveItemData data{removal.object, static_cast<std::int32_t>(removal.count)};
        data.stackData.push_back(*index);
        removal.owner->RemoveItem(data);
        const auto after = Count(*removal.owner, removal.object);
        removal.removed = before > after ? std::min(before - after, removal.count) : 0;
        if (before < removal.count || after != before - removal.count) return false;
    }
    return true;
}

std::optional<std::map<RE::BGSComponent*, std::uint64_t>> ExpectedTotals(
    const Containers& containers, const EngineCosts& costs, const Scrap& scrap)
{
    std::map<RE::BGSComponent*, std::uint64_t> totals;
    for (const auto& entry : scrap) {
        const auto* misc = entry.first->As<RE::TESObjectMISC>();
        if (!misc || !misc->componentData) return std::nullopt;
        for (const auto& component : *misc->componentData) {
            auto* form = component.first ? component.first->As<RE::BGSComponent>() : nullptr;
            if (!form || !form->scrapItem) return std::nullopt;
            totals[form] = Count(containers, form);
        }
    }
    for (const auto& cost : costs) {
        auto* component = cost.first->As<RE::BGSComponent>();
        const auto found = totals.find(component);
        if (found == totals.end() || found->second < cost.second.i) return std::nullopt;
        found->second -= cost.second.i;
    }
    return totals;
}
}

Quote QuoteCosts(RE::WorkbenchMenuBase& menu, const std::vector<Cost>& costs)
{
    Quote quote;
    const auto totals = MergeCosts(costs);
    if (totals.empty() || spending.test()) return quote;
    auto engineCosts = ToEngine(totals);
    Scrap scrap;
    quote.affordable = MakePlan(menu, engineCosts, scrap);
    const auto containers = InventorySources(menu);
    for (const auto& [component, count] : totals) quote.lines.push_back({component, count, Count(containers, component)});
    return quote;
}

SpendResult Spend(RE::WorkbenchMenuBase& menu, const std::vector<Cost>& requested, Write write, void* context)
{
    const auto totals = MergeCosts(requested);
    if (totals.empty() || !write || spending.test_and_set()) return SpendResult::Unavailable;
    struct ClearFlag { ~ClearFlag() { spending.clear(); } } clearFlag;
    auto costs = ToEngine(totals);
    Scrap scrap;
    if (!MakePlan(menu, costs, scrap)) return SpendResult::Missing;
    auto containers = InventorySources(menu);
    std::vector<Removal> removals;
    if (!PrepareRemovals(containers, scrap, removals)) return SpendResult::Unavailable;
    const auto destination = menu.workbenchContainerRef ? menu.workbenchContainerRef :
        RE::NiPointer<RE::TESObjectREFR>{RE::PlayerCharacter::GetSingleton()};
    if (std::ranges::none_of(containers, [&](const auto& owner) { return owner == destination; }))
        containers.push_back(destination);
    const auto expected = ExpectedTotals(containers, costs, scrap);
    if (!expected) return SpendResult::Unavailable;
    if (!Reserve(removals)) {
        Refund(removals);
        menu.UpdateOptimizedAutoBuildInv();
        return SpendResult::RemoveFailed;
    }
    if (!write(context)) {
        Refund(removals);
        menu.UpdateOptimizedAutoBuildInv();
        return SpendResult::WriteFailed;
    }
    using Function = void (*)(EngineCosts*, Scrap&, RE::TESObjectREFR&, bool);
    static REL::Relocation<Function> giveChange{ids::Components::GiveSpareChangeToPlayer};
    giveChange(&costs, scrap, *destination, false);
    menu.UpdateOptimizedAutoBuildInv();
    for (const auto& [component, count] : *expected) {
        if (Count(containers, component) != count) {
            spdlog::error("components: balance mismatch for {:08X} after a purchase", component->GetFormID());
            return SpendResult::Unbalanced;
        }
    }
    return SpendResult::Spent;
}
}
