#include "fusionframework/Game.h"
#include "HandStacksGame.h"
#include "fusionframework/LeftHand.h"
#include "fusionframework/Condition.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/ItemInstance.h"
#include <array>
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
    const auto source = handstacks::Identify(*selected.stack);
    const auto binding = handstacks::Lookup(owner->GetFormID(), selected.object);
    const auto peer = binding.left.Same(source) ? binding.right : binding.left;
    MatchSelection match(selected);
    WriteHealth write(health);
    write.shouldSplitStacks = split;
    owner->FindAndWriteStackDataForInventoryItem(selected.object, match, write);
    if (!write.written) return {};
    NotifyChanged();
    // The engine can merge the written stack away after the callback. A missing
    // receipt does not undo the write and must never cause a consumed kit refund.
    RE::BSAutoReadLock lock{owner->inventoryList->rwLock};
    auto receipt = [&](Stack& stack) -> WriteResult {
        if (wasEquipped && stack.IsEquipped())
            handstacks::Written(owner->GetFormID(), selected.object, source, handstacks::Identify(stack));
        return {true, Capture(*owner, selected.object, stack)};
    };
    for (auto& item : owner->inventoryList->data) {
        if (item.object != selected.object) continue;
        Stack* fallback{};
        bool ambiguous{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
            if (!stack->count || InstanceHealth(stack->extra.get()) != health) continue;
            // A twin can already have the new health. Always prefer the actual write receipt.
            if (stack == write.written.get()) return receipt(*stack);
            if (wasEquipped && stack->IsEquipped() && !peer.Same(handstacks::Identify(*stack)) &&
                Attachments(*stack) == selected.attachments &&
                Instance(*stack) == selected.instance.get()) {
                ambiguous |= fallback != nullptr;
                fallback = stack;
            }
        }
        if (fallback && !ambiguous) return receipt(*fallback);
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
    const auto binding = handstacks::Lookup(actor->GetFormID(), selected.object);
    if (binding.left.Same(handstacks::Identify(*selected.stack)) &&
        lefthand::Equipped(*actor, lefthand::kLeftIndex).object == selected.object) {
        if (actor->IsPlayerRef()) PlayBreakSound(*selected.object);
        lefthand::Unequip(*actor);
        const bool cleared = !selected.stack->IsEquipped() &&
            lefthand::Equipped(*actor, lefthand::kLeftIndex).object != selected.object;
        if (cleared) NotifyChanged();
        return cleared;
    }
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
    // A restored equip index may precede the left stack. Do not charge the right copy in that interval.
    const bool sameForm = equipIndex == lefthand::kLeftIndex && lefthand::Equipped(actor, lefthand::kRightIndex).object == weapon;
    std::array<bool, 2> matches{};
    RE::BSAutoReadLock lock{actor.inventoryList->rwLock};
    std::array<Stack*, 2> worn{};
    std::array<std::uint32_t, 2> indices{};
    std::size_t count{};
    for (auto& item : actor.inventoryList->data) {
        if (item.object != weapon) continue;
        std::uint32_t current{};
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get(), ++current) {
            if (!stack->count || !stack->IsEquipped()) continue;
            if (count == worn.size()) return std::nullopt;
            matches[count] = item.GetInstanceData(current) == equipped.instanceData.get();
            indices[count] = current;
            worn[count++] = stack;
        }
    }
    if (handstacks::MissingLeft(sameForm, count) || (count == 1 && !matches[0])) return std::nullopt;
    auto hand = WornStack(count, equipIndex);
    if (count == 2) {
        const std::array keys{handstacks::Identify(*worn[0]), handstacks::Identify(*worn[1])};
        hand = handstacks::Lookup(actor.GetFormID(), weapon).ForWear(keys, equipIndex, matches[0], matches[1]);
        static std::atomic_uint logged{};
        if (logged.fetch_add(1) < 16)
            spdlog::info("condition: twins {:08X} hand={} stack={} health={:.4f}", weapon->formID, equipIndex,
                hand ? indices[*hand] : UINT32_MAX, hand ? InstanceHealth(worn[*hand]->extra.get()) : -1.0F);
    }
    if (!hand) return std::nullopt;
    return Capture(actor, weapon, *worn[*hand]);
}
}
