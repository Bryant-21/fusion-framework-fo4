#include "fusionframework/Game.h"
#include "fusionframework/Condition.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/ItemInstance.h"
#include <atomic>

namespace fusionframework::condition {
using itemrules::InstanceHealth;
namespace {

using Stack = RE::BGSInventoryItem::Stack;
std::atomic_uint64_t generation{};
std::atomic_uint64_t revision{};

void PlayBreakSound(RE::TESBoundObject& object)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    auto* audio = RE::BSAudioManager::GetSingleton();
    auto* player = RE::PlayerCharacter::GetSingleton();
    // UILockpickingPickBreak for weapons, UIModsBreakDown for armor; power armor keeps the game's own destroyed beep.
    const auto* armor = object.As<RE::TESObjectARMO>();
    const auto id = !armor ? 0x0C1916u : armor->HasKeyword(RE::PowerArmor::GetArmorKeyword()) ? 0x186DE0u : 0x11283Fu;
    auto* sound = data ? fusionframework::forms::LookupForm<RE::BGSSoundDescriptorForm>(id, "Fallout4.esm") : nullptr;
    RE::BSSoundHandle handle;
    const bool acquired = audio && sound && audio->GetSoundHandle(handle, sound, 0.0F, 0x10);
    if (acquired && player) handle.SetPosition(player->GetPosition());
    const bool played = acquired && handle.Play();
    spdlog::info("condition: break sound for {:08X}, descriptor={:08X}, played={}",
        object.formID, sound ? sound->formID : 0, played);
}

RE::TBO_InstanceData* Instance(const Stack& stack)
{
    const auto* extra = stack.extra ? stack.extra->GetByType<RE::ExtraInstanceData>() : nullptr;
    return extra ? extra->data.get() : nullptr;
}

std::vector<std::uint32_t> Attachments(const Stack& stack)
{
    std::vector<std::uint32_t> result;
    const auto* mods = stack.extra ? stack.extra->GetByType<RE::BGSObjectInstanceExtra>() : nullptr;
    if (mods && mods->values) {
        for (const auto& mod : mods->GetIndexData()) if (!mod.disabled) result.push_back(mod.objectID);
    }
    return result;
}

EquipmentSelection Capture(RE::TESObjectREFR& owner, RE::TESBoundObject* object, Stack& stack)
{
    EquipmentSelection result;
    result.owner = owner.GetHandle();
    result.object = object;
    result.stack.reset(&stack);
    result.instance.reset(Instance(stack));
    result.attachments = Attachments(stack);
    result.count = stack.count;
    result.generation = generation.load();
    result.health = InstanceHealth(stack.extra.get());
    return result;
}

class MatchSelection : public RE::BGSInventoryItem::StackDataCompareFunctor {
public:
    explicit MatchSelection(const EquipmentSelection& selected) : selected_(selected) {}
    bool CompareData(const Stack& stack) override
    {
        return &stack == selected_.stack.get() && stack.count == selected_.count && stack.count > 0 &&
            Instance(stack) == selected_.instance.get() &&
            InstanceHealth(stack.extra.get()) == selected_.health && Attachments(stack) == selected_.attachments;
    }
private:
    const EquipmentSelection& selected_;
};

class WriteHealth : public RE::BGSInventoryItem::StackDataWriteFunctor {
public:
    explicit WriteHealth(float health) : health_(health) { transferEquippedToSplitStack = true; }
    void WriteDataImpl(RE::TESBoundObject&, Stack& stack) override
    {
        if (!stack.extra) stack.extra.reset(new RE::ExtraDataList());
        stack.extra->SetHealthPerc(health_);
        // Keep the initialization marker when a repair reaches exactly 100%.
        if (!stack.extra->GetByType<RE::ExtraHealth>()) stack.extra->AddExtra(new RE::ExtraHealth(health_));
        written.reset(&stack);
    }
    RE::BSTSmartPointer<Stack> written;
private:
    float health_;
};
}

std::optional<EquipmentSelection> SelectEquipment(RE::TESObjectREFR& owner,
    RE::TESBoundObject* object, std::uint32_t stackID)
{
    if (!object || (!object->As<RE::TESObjectWEAP>() && !object->As<RE::TESObjectARMO>()) || !owner.inventoryList)
        return std::nullopt;
    RE::BSAutoReadLock lock{owner.inventoryList->rwLock};
    for (auto& item : owner.inventoryList->data) {
        if (item.object != object) continue;
        std::uint32_t index{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
            if (index == stackID && stack->count) return Capture(owner, object, *stack);
        }
    }
    return std::nullopt;
}

std::optional<EquipmentSelection> RefreshSelection(const EquipmentSelection& selected)
{
    if (selected.generation != generation.load()) return std::nullopt;
    const auto owner = selected.owner.get();
    if (!owner || !owner->inventoryList) return std::nullopt;
    RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
    for (auto& item : owner->inventoryList->data) {
        if (item.object != selected.object) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
            if (stack == selected.stack.get() && stack->count && Instance(*stack) == selected.instance.get() &&
                Attachments(*stack) == selected.attachments) return Capture(*owner, selected.object, *stack);
        }
    }
    return std::nullopt;
}

static WriteResult ApplyCondition(const EquipmentSelection& selected, float health, bool split)
{
    if (!std::isfinite(health) || health < 0 || health > 2 || !selected.object || !selected.stack)
        return {};
    if (selected.generation != generation.load()) return {};
    const auto owner = selected.owner.get();
    if (!owner || !owner->inventoryList) return {};
    const bool wasEquipped = selected.stack->IsEquipped();
    MatchSelection match(selected);
    WriteHealth write(health);
    write.shouldSplitStacks = split;
    owner->FindAndWriteStackDataForInventoryItem(selected.object, match, write);
    if (!write.written) return {};
    NotifyChanged();
    // The engine can merge the written stack away after the callback. A missing
    // receipt does not undo the write and must never cause a consumed kit refund.
    RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
    for (auto& item : owner->inventoryList->data) {
        if (item.object != selected.object) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
            if (!stack->count || InstanceHealth(stack->extra.get()) != health) continue;
            if (stack == write.written.get()) return {true, Capture(*owner, selected.object, *stack)};
            if (wasEquipped && stack->IsEquipped() && Attachments(*stack) == selected.attachments &&
                Instance(*stack) == selected.instance.get()) return {true, Capture(*owner, selected.object, *stack)};
        }
    }
    return {true, std::nullopt};
}

WriteResult WriteCondition(const EquipmentSelection& selected, float health)
{
    return ApplyCondition(selected, health, true);
}

WriteResult WriteStackCondition(const EquipmentSelection& selected, float health)
{
    return ApplyCondition(selected, health, false);
}

bool SelectionIsCurrent(const EquipmentSelection& selected)
{
    if (selected.generation != generation.load()) return false;
    const auto owner = selected.owner.get();
    if (!owner || !owner->inventoryList) return false;
    RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
    MatchSelection match(selected);
    for (auto& item : owner->inventoryList->data) {
        if (item.object != selected.object) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get())
            if (match.CompareData(*stack)) return true;
    }
    return false;
}

bool UnequipBroken(const EquipmentSelection& selected)
{
    if (selected.generation != generation.load()) return false;
    const auto owner = selected.owner.get();
    auto* actor = owner ? owner->As<RE::Actor>() : nullptr;
    auto* manager = RE::ActorEquipManager::GetSingleton();
    if (!actor || !manager || !actor->inventoryList || !selected.stack || CanEquip(InstanceHealth(selected.stack->extra.get())))
        return false;
    std::optional<std::uint32_t> stackID;
    RE::BSTSmartPointer<RE::TBO_InstanceData> instance;
    {
        RE::BSAutoReadLock lock{actor->inventoryList->rwLock};
        for (auto& item : actor->inventoryList->data) {
            if (item.object != selected.object) continue;
            std::uint32_t index{};
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++index) {
                if (stack != selected.stack.get() || !stack->IsEquipped()) continue;
                stackID = index;
                instance.reset(item.GetInstanceData(index));
                break;
            }
        }
    }
    if (!stackID) return false;
    const RE::BGSObjectInstance object{selected.object, instance.get()};
    if (actor->IsPlayerRef()) PlayBreakSound(*selected.object);
    // Its answer is whether extra data was deleted, not whether the item came off.
    manager->UnequipObject(actor, &object, 1, nullptr, *stackID, false, true, true, true, nullptr);
    if (selected.stack->IsEquipped()) return false;
    NotifyChanged();
    return true;
}

bool UnequipBroken(const WriteResult& written)
{
    return written.applied && written.selected && UnequipBroken(*written.selected);
}

void NotifyChanged() { ++revision; }
std::uint64_t Revision() { return revision.load(); }
void InvalidateSelections() { ++generation; NotifyChanged(); }

std::optional<EquipmentSelection> SelectEquippedWeapon(RE::Actor& actor, const RE::BGSObjectInstance& equipped, std::uint32_t equipIndex)
{
    auto* weapon = equipped.object ? equipped.object->As<RE::TESObjectWEAP>() : nullptr;
    if (!weapon || !actor.inventoryList) return std::nullopt;
    std::vector<std::pair<std::uint32_t, RE::BSTSmartPointer<Stack>>> worn;
    {
        RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
        for (auto& item : actor.inventoryList->data) {
            if (item.object != weapon) continue;
            std::uint32_t current{};
            for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++current) {
                if (!stack->count || !stack->IsEquipped() || item.GetInstanceData(current) != equipped.instanceData.get()) continue;
                worn.emplace_back(current, nullptr).second.reset(stack);
            }
        }
    }
    const auto hand = WornStack(worn.size(), equipIndex);
    static std::atomic_uint logged{};
    if (worn.size() > 1 && logged.fetch_add(1) < 8)
        spdlog::info("condition: {} worn stacks of {:08X} share one instance; hand {} takes {}", worn.size(), weapon->formID, equipIndex,
            hand ? std::format("stack {}", worn[*hand].first) : std::string{"none"});
    if (!hand) return std::nullopt;
    auto selected = SelectEquipment(actor, weapon, worn[*hand].first);
    if (!selected || selected->stack != worn[*hand].second || !selected->stack->IsEquipped()) return std::nullopt;
    return selected;
}
}
