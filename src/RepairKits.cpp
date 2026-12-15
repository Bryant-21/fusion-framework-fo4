#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/PluginCatalog.h"
#include "fusionframework/RepairKitRules.h"
#include "fusionframework/RepairKits.h"

#include <format>
#include <mutex>

namespace fusionframework::condition {
namespace {
std::mutex kitMutex;
std::vector<RepairKit> kits;

bool Add(RE::TESObjectMISC* item, float repairsTo)
{
    using repairkits::AddResult;
    AddResult result;
    float listed{};
    {
        const std::scoped_lock lock(kitMutex);
        result = repairkits::Add(kits, RepairKit{item, repairsTo});
        if (result == AddResult::OtherLevel) listed = std::ranges::find(kits, item, &RepairKit::item)->repairsTo;
    }
    switch (result) {
    case AddResult::Added:
        spdlog::info("condition: {:08X} is a repair kit to {:.0f}%", item->formID, repairsTo * 100.0F);
        return true;
    case AddResult::AlreadyListed:
        return true;
    case AddResult::OtherLevel:
        spdlog::warn("condition: {:08X} is already a repair kit to {:.0f}%; {:.0f}% ignored", item->formID, listed * 100.0F,
            repairsTo * 100.0F);
        return false;
    case AddResult::BadLevel:
        spdlog::error("condition: {:08X} refused as a repair kit: it may repair to 100% or 150%, not {:.0f}%", item->formID,
            repairsTo * 100.0F);
        return false;
    }
    return false;
}

// At the first call, which is kGameDataReady at the earliest, so the files' items are loaded.
void LoadCatalogs()
{
    static std::once_flag once;
    std::call_once(once, [] {
        for (const auto& document : catalog::LoadDocuments("FusionFramework", "RepairKits")) {
            std::vector<std::string> errors;
            for (const auto& row : repairkits::ParseRows(document.json, errors)) {
                if (auto* item = forms::LookupForm<RE::TESObjectMISC>(row.item.id, row.item.plugin)) Add(item, row.repairsTo);
                else errors.push_back(std::format("{:06X}:{} is not a loaded misc item", row.item.id, row.item.plugin));
            }
            for (const auto& error : errors) spdlog::error("condition: RepairKits/{}.json: {}; skipped", document.plugin, error);
        }
    });
}
}  // namespace

bool AddRepairKit(RE::TESObjectMISC* item, float repairsTo)
{
    LoadCatalogs();
    if (!item || !item->Is(RE::ENUM_FORM_ID::kMISC)) {
        spdlog::error("condition: {:08X} refused as a repair kit: not a misc item", item ? item->formID : 0);
        return false;
    }
    return Add(item, repairsTo);
}

std::vector<RepairKit> RepairKits()
{
    LoadCatalogs();
    const std::scoped_lock lock(kitMutex);
    return kits;
}

}  // namespace fusionframework::condition
