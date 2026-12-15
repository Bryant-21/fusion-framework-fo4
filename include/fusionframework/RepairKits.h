#pragma once
// The repair kits every condition mod shares (docs/condition.md). Any mod adds a kit, here or with a
// Data/F4SE/Plugins/FusionFramework/RepairKits/<plugin>.json file; a condition mod reads the list whenever it needs it
// (counting, repairing, menus), because other plugins add theirs at their own kGameDataReady. Hooks nothing.
#include <RE/Fallout.h>

#include <vector>

namespace fusionframework::condition {

struct RepairKit {
    RE::TESObjectMISC* item{};
    float repairsTo{};  // the condition a repair with this kit reaches: 1 full, 1.5 overrepaired
};

// Lists `item` as a repair kit. Only misc items, and only 1 and 1.5 for now; anything else is refused with a log line.
// An item already listed keeps its first level. True when the item is listed at `repairsTo`. kGameDataReady or later,
// any thread.
bool AddRepairKit(RE::TESObjectMISC* item, float repairsTo);
// Every kit, in the order they were added. kGameDataReady or later, any thread.
std::vector<RepairKit> RepairKits();

}  // namespace fusionframework::condition
