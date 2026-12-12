#include "fusionframework/Game.h"
#include "fusionframework/VendorRules.h"
#include "fusionframework/Vendors.h"

#include "Ordered.h"

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

namespace fusionframework::vendors {
namespace {
// "FFVR": the vendor restock ledger in FusionFramework's co-save.
constexpr std::uint32_t kSaveTag = 'FFVR';

detail::Ordered<Listener> listeners;
detail::Ordered<PurchaseBlocker> blockers;
std::mutex installMutex, restockMutex;
Restocks restocks;
REL::Relocation<void (*)(RE::BarterMenu*, bool)> originalUpdate;
REL::Relocation<void (*)(RE::BarterMenu*, std::uint32_t, std::uint32_t, bool)> originalTransfer;
bool installed{}, transferInstalled{};

void UpdateHook(RE::BarterMenu* menu, bool inContainer)
{
    static thread_local bool updating{};
    const bool nested = std::exchange(updating, true);
    originalUpdate(menu, inContainer);
    if (nested) return;
    Update update{menu};
    const auto chest = menu->vendorChestRef.get();
    auto* data = RE::TESDataHandler::GetSingleton();
    if (chest && chest->inventoryList && data) {
        // Which factions vend from a chest is static data: scan all factions once per chest, not on every menu update.
        static std::uint32_t scannedChest{};
        static std::vector<RE::TESFaction*> factions;
        if (scannedChest != chest->formID) {
            factions.clear();
            for (auto* faction : data->GetFormArray<RE::TESFaction>()) {
                if (!faction || !(faction->data.flags & 0x4000) || faction->vendorData.merchantContainer != chest.get()) continue;
                factions.push_back(faction);
            }
            scannedChest = chest->formID;
        }
        std::optional<std::uint32_t> reset;
        for (const auto* faction : factions) reset = std::max(reset.value_or(0), faction->vendorData.lastDayReset);
        if (reset) {
            update.chest = chest.get();
            update.factions = factions;
            update.reset = *reset;
            {
                const std::scoped_lock lock(restockMutex);
                update.newStock = restocks.Begin(chest->formID, *reset);
            }
            static const RE::BarterMenu* lastMenu{};
            update.firstUpdate = std::exchange(lastMenu, menu) != menu;
        }
    }
    bool changed{};
    listeners.ForEach([&](Listener listener) { changed |= listener(update); });
    if (changed) originalUpdate(menu, true);
    updating = false;
}

bool PurchaseBlocked(RE::BarterMenu& menu, std::uint32_t index)
{
    const auto* inventory = RE::BGSInventoryInterface::GetSingleton();
    const auto* entry = menu.GetInventoryItemByListIndex(true, index);
    // The other rows on the vendor's side are the player's own items, offered in this trade.
    if (!inventory || !entry || std::ranges::none_of(menu.containerInv.stackedEntries, [&](const auto& row) { return &row == entry; }))
        return false;
    const auto* item = inventory->RequestInventoryItem(entry->invHandle.id);
    bool blocked{};
    if (item && item->object) blockers.ForEach([&](PurchaseBlocker blocker) { blocked = blocked || blocker(*item->object); });
    return blocked;
}

void TransferHook(RE::BarterMenu* menu, std::uint32_t index, std::uint32_t count, bool fromContainer)
{
    if (!fromContainer || !PurchaseBlocked(*menu, index)) originalTransfer(menu, index, count, fromContainer);
}
}

bool AddListener(std::int32_t order, Listener listener)
{
    {
        const std::scoped_lock lock(installMutex);
        if (!installed) {
            REL::Relocation<std::uintptr_t> table{RE::VTABLE::BarterMenu[0]};
            originalUpdate = table.write_vfunc(0x20, UpdateHook);
            installed = true;
            spdlog::info("vendors: BarterMenu update chained");
        }
    }
    listeners.Add(order, listener);
    return true;
}

bool AddPurchaseBlocker(std::int32_t order, PurchaseBlocker blocker)
{
    {
        const std::scoped_lock lock(installMutex);
        if (!transferInstalled) {
            REL::Relocation<std::uintptr_t> table{RE::VTABLE::BarterMenu[0]};
            originalTransfer = table.write_vfunc(0x15, TransferHook);
            transferInstalled = true;
            spdlog::info("vendors: BarterMenu transfer chained");
        }
    }
    blockers.Add(order, blocker);
    return true;
}

void Save(const F4SE::SerializationInterface* serial)
{
    const std::scoped_lock lock(restockMutex);
    if (restocks.resets.empty() || !serial->OpenRecord(kSaveTag, 1)) return;
    for (const auto& [chest, reset] : restocks.resets) {
        const std::uint32_t words[]{chest, reset};
        if (!serial->WriteRecordData(words, sizeof(words))) spdlog::error("vendors: restock save failed");
    }
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kSaveTag) return false;
    if (version != 1 || length % 8 || length > 1024 * 1024) return true;
    const std::scoped_lock lock(restockMutex);
    for (std::uint32_t offset = 0; offset < length; offset += 8) {
        std::uint32_t words[2];
        if (serial->ReadRecordData(words, sizeof(words)) != sizeof(words)) break;
        if (const auto chest = serial->ResolveFormID(words[0]); chest && *chest) restocks.resets[*chest] = words[1];
    }
    return true;
}

void Revert()
{
    const std::scoped_lock lock(restockMutex);
    restocks.resets.clear();
}
}
