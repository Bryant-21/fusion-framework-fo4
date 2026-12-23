#pragma once
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/ButtonHints.h"

namespace fusionui::styles::inventory {
    namespace view = fusionui::screens;
    view::ListResult InventoryPanel(view::Side, const view::Panel&, std::span<const view::Item>, view::ListModel&, bool focused, const view::Nav&, bool prices);
    int TabBar(std::span<const std::string>, int selected, std::span<const bool> enabled);
    float ItemCard(const view::Item&, float centerX, float bottom, view::CardLook, float threshold);
    void EffectLines(std::span<const view::Effect>, float centerX, float bottom);
    view::TradeResult TradeMenu(const view::TradeView&, const view::Nav&, const view::Item* card, float threshold, bool priceHeading);
    // Both lists widen when either carries columns or search, so names keep their room and the window stays symmetrical.
    inline bool HasHeader(const view::Panel& panel) { return !panel.headings.empty() || panel.search || !panel.pager.empty(); }
    inline bool WideLists(const view::TradeView& model) { return HasHeader(model.player) || HasHeader(model.other); }
    // Centred on `center`, 48 tall.
    void Balance(const view::TradeBalance&, float center, float top, ImU32 ink);
    // The panel's search field, typed into; the caller draws its frame. Everything in pixels.
    void SearchInput(view::Side side, const view::Panel& panel, ImVec2 min, ImVec2 max, ImFont* font, float size, float inset, ImU32 ink, ImU32 hintInk,
                     bool enabled);
    int InspectCard(const view::Item&, std::span<const view::Hint>, float threshold);
    void WorkbenchItems(const view::WorkbenchList&);
    view::PipBoyResult InventoryList(const view::PipBoyView&, const view::Nav&);
    view::ModalResult PipBoyQuantity(std::string_view, core::inventory::Quantity&, const view::Nav&, ImU32 tint);
    view::ModalResult Quantity(const view::QuantityModal&, core::inventory::Quantity&, const view::Nav&, const view::QuantityTotal&);
    int Confirm(const view::ConfirmModal&, int& selected, const view::Nav&);
    view::RepairPress ConfirmPanel(const view::RepairModal&, int& selected, const view::Nav&, float threshold);
}
