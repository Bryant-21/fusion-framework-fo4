#pragma once
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/InventoryModals.h"

namespace fusionui::screens {
    // Threshold is a fraction of normal condition. Values outside (0, 1) omit the marker.
    TradeResult TradeMenu(const TradeView& view, const Nav& nav, const Item* card, float threshold);
    float ItemCard(const Item& item, float centerX, float bottom, CardLook look, float threshold);
    int InspectCard(const Item& item, std::span<const Hint> hints, float threshold);
    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav, float threshold);
}
