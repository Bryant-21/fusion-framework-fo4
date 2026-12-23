#pragma once
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/InventoryModals.h"

namespace fusionui::screens {
    // ListResult::heading and Panel::sortedHeading of the price and condition headings, beside the Panel::headings indices.
    inline constexpr int kPriceHeading = 100, kConditionHeading = 101;

    // `threshold`: where the condition bar gets its notch, as a fraction of full condition; outside (0, 1) draws none.
    // A barter list drawn through this overload also has a clickable price heading (kPriceHeading).
    // `card` is drawn as the item card in place of the selected row; null draws the row itself.
    TradeResult TradeMenu(const TradeView& view, const Nav& nav, const Item* card, float threshold);
    float ItemCard(const Item& item, float centerX, float bottom, CardLook look, float threshold);
    int InspectCard(const Item& item, std::span<const Hint> hints, float threshold);
    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav, float threshold);
}
