#include <atomic>
#include "fusionui/screens/ConditionCards.h"
#include "fusionui/screens/Layout.h"
#include "fusionui/screens/Style.h"
#include "screens/Fallback.h"
#include "core/ScreenStyles.h"
#include "styles/common/Menus.h"
#include "styles/common/CampBuild.h"

#include <algorithm>
#include <cfloat>
#include <iostream>

namespace fusionui::screens {
    namespace {
        FallbackLogger fallbackLogger{};
        core::screens::Fallbacks reported;
    }

    namespace detail {
        bool NativeGameStyle() {
            const auto family = modern::theme::CurrentAppearance().family;
            return family == modern::theme::Family::Fallout4 || family == modern::theme::Family::Fallout3 ||
                   family == modern::theme::Family::NewVegas || family == modern::theme::Family::Skyrim ||
                   family == modern::theme::Family::Starfield;
        }

        void Fallback(std::string_view screen) {
            const auto requested = modern::theme::CurrentAppearance().family;
            if (!core::screens::FirstFallback(reported, screen, requested, modern::theme::Family::Fallout76)) return;
            const auto style = modern::appearance::FamilyName(requested);
            if (fallbackLogger) fallbackLogger(screen, style);
            else std::clog << "fusionui: " << screen << " has no " << style << " renderer; using fo76\n";
        }
    }

    void SetFallbackLogger(FallbackLogger logger) { fallbackLogger = logger; }
}

#include "styles/fo76/InventoryModals.h"
#include "styles/common/Inventory.h"
#include "styles/fo76/CampBuild.h"
#include "styles/fo76/DeathScreen.h"
#include "styles/fo76/DailyOps.h"
#include "styles/fo76/Wheel.h"
#include "styles/fo76/Inventory.h"
#include "styles/fo76/MainMenu.h"
#include "styles/fo76/Keypad.h"
#include "styles/fo76/PhotoMode.h"

namespace fusionui::screens {
    using detail::Fallback;
    using detail::NativeGameStyle;

    ListResult InventoryPanel(Side side, const Panel& panel, std::span<const Item> items, ListModel& model, bool focused, const Nav& nav, bool prices) {
        if (NativeGameStyle()) return styles::inventory::InventoryPanel(side, panel, items, model, focused, nav, prices);
        Fallback("Inventory");
        return fusionui::fo76::InventoryPanel(side, panel, items, model, focused, nav, prices);
    }

    int TabBar(std::span<const std::string> tabs, int selected, std::span<const bool> enabled) {
        if (NativeGameStyle()) return styles::inventory::TabBar(tabs, selected, enabled);
        Fallback("Inventory");
        return fusionui::fo76::TabBar(tabs, selected, enabled);
    }

    float ItemCard(const Item& item, float centerX, float bottom, CardLook look) {
        return fusionui::screens::ItemCard(item, centerX, bottom, look, 0.0F);
    }

    float ItemCard(const Item& item, float centerX, float bottom, CardLook look, float threshold) {
        if (NativeGameStyle()) return styles::inventory::ItemCard(item, centerX, bottom, look, threshold);
        Fallback("Item card");
        return fusionui::fo76::ItemCard(item, centerX, bottom, look, threshold);
    }

    void EffectLines(std::span<const Effect> effects, float centerX, float bottom) {
        if (NativeGameStyle()) return styles::inventory::EffectLines(effects, centerX, bottom);
        Fallback("Item card");
        fusionui::fo76::EffectLines(effects, centerX, bottom);
    }

    TradeResult TradeMenu(const TradeView& view, const Nav& nav) {
        if (NativeGameStyle()) return styles::inventory::TradeMenu(view, nav, nullptr, 0.0F, false);
        Fallback("Trade");
        return fusionui::fo76::TradeMenu(view, nav);
    }

    TradeResult TradeMenu(const TradeView& view, const Nav& nav, const Item* card, float threshold) {
        if (NativeGameStyle()) return styles::inventory::TradeMenu(view, nav, card, threshold, true);
        Fallback("Trade");
        return fusionui::fo76::TradeMenu(view, nav, card, threshold, true);
    }

    int InspectCard(const Item& item, std::span<const Hint> hints) {
        return fusionui::screens::InspectCard(item, hints, 0.0F);
    }

    int InspectCard(const Item& item, std::span<const Hint> hints, float threshold) {
        if (NativeGameStyle()) return styles::inventory::InspectCard(item, hints, threshold);
        Fallback("Inspect");
        return fusionui::fo76::InspectCard(item, hints, threshold);
    }

    void WorkbenchItems(const WorkbenchList& list) {
        if (NativeGameStyle()) return styles::inventory::WorkbenchItems(list);
        Fallback("Workbench");
        fusionui::fo76::WorkbenchItems(list);
    }

    PipBoyResult InventoryList(const PipBoyView& view, const Nav& nav) {
        if (NativeGameStyle()) return styles::inventory::InventoryList(view, nav);
        Fallback("Inventory");
        return fusionui::fo76::InventoryList(view, nav);
    }

    ModalResult PipBoyQuantity(std::string_view header, core::inventory::Quantity& quantity, const Nav& nav, ImU32 tint) {
        if (NativeGameStyle()) return styles::inventory::PipBoyQuantity(header, quantity, nav, tint);
        Fallback("Modals");
        return fusionui::fo76::PipBoyQuantity(header, quantity, nav, tint);
    }

    KeypadOutcome Keypad(KeypadModel& model) {
        if (NativeGameStyle()) return styles::menus::Keypad(model);
        Fallback("Keypad");
        return fusionui::fo76::Keypad(model);
    }

    void PhotoMode(const PhotoModeView& view) { PhotoMode(view, fusionui::screens::PhotoModeKeys{}); }
    void PhotoMode(const PhotoModeView& view, const PhotoModeKeys& keys) {
        if (NativeGameStyle()) return styles::menus::PhotoMode(view, keys);
        Fallback("Photo mode");
        fusionui::fo76::PhotoMode(view, keys);
    }

    ModalResult Quantity(const QuantityModal& modal, core::inventory::Quantity& quantity, const fo4::Nav& nav) { return Quantity(modal, quantity, nav, {}); }

    ModalResult Quantity(const QuantityModal& modal, core::inventory::Quantity& quantity, const fo4::Nav& nav, const QuantityTotal& total) {
        if (NativeGameStyle()) return styles::inventory::Quantity(modal, quantity, nav, total);
        Fallback("Modals");
        return fusionui::fo76::Quantity(modal, quantity, nav, total);
    }

    int Confirm(const ConfirmModal& modal, int& selected, const fo4::Nav& nav) {
        if (NativeGameStyle()) return styles::inventory::Confirm(modal, selected, nav);
        Fallback("Modals");
        return fusionui::fo76::Confirm(modal, selected, nav);
    }

    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav) {
        return fusionui::screens::ConfirmPanel(modal, selected, nav, 0.0F);
    }

    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav, float threshold) {
        if (NativeGameStyle()) return styles::inventory::ConfirmPanel(modal, selected, nav, threshold);
        Fallback("Modals");
        return fusionui::fo76::ConfirmPanel(modal, selected, nav, threshold);
    }
}

namespace fusionui::screens::camp {
    namespace {
        std::atomic_bool fo76Style{true};
        bool NativeGameStyle() { return !fo76Style && detail::NativeGameStyle(); }
    }

    void SetFo76Style(bool fo76) { fo76Style = fo76; }

    Palette Tinted(const Palette& fo76, ImU32 hud) {
        return fusionui::fo76::camp::Tinted(fo76, hud);
    }

    Input ReadInput() {
        return fusionui::fo76::camp::ReadInput();
    }

    Result Menu(const Model& model, const Input& input) {
        if (NativeGameStyle()) return styles::camp::Menu(model, input);
        if (!fo76Style) Fallback("C.A.M.P.");
        return fusionui::fo76::camp::Menu(model, input);
    }

    core::camp::NavShape ShapeOf(const Model& model) {
        if (NativeGameStyle()) return styles::camp::ShapeOf(model);
        return fusionui::fo76::camp::ShapeOf(model);
    }

    Layout LayoutFor(float width, float height) {
        if (NativeGameStyle()) return styles::camp::LayoutFor(width, height);
        return fusionui::fo76::camp::LayoutFor(width, height);
    }

    float CardBottom(const Card& card, bool expanded) {
        if (NativeGameStyle()) return styles::camp::CardBottom(card, expanded);
        return fusionui::fo76::camp::CardBottom(card, expanded);
    }

    std::pair<float, float> CardSpan(const Layout& layout, bool expanded) {
        if (NativeGameStyle()) return styles::camp::CardSpan(layout, expanded);
        return fusionui::fo76::camp::CardSpan(layout, expanded);
    }

    bool CardExpandable(const Card& card) {
        if (NativeGameStyle()) return styles::camp::CardExpandable(card);
        return fusionui::fo76::camp::CardExpandable(card);
    }
    float CardScrollLimit(const Card& card) {
        if (NativeGameStyle()) return styles::camp::CardScrollLimit(card);
        return fusionui::fo76::camp::CardScrollLimit(card);
    }
}

namespace fusionui::screens::death {
    void Draw(const Model& model, float alpha) {
        if (NativeGameStyle()) return styles::menus::DrawDeath(model, alpha);
        Fallback("Death");
        fusionui::fo76::death::Draw(model, alpha);
    }
}

namespace fusionui::screens::hud {
    int DailyOpsReportScreen(const DailyOpsReport& report, const Palette& palette, float alpha) {
        if (NativeGameStyle()) return styles::menus::DrawDailyOps(report, palette, alpha);
        Fallback("Daily Ops");
        return fusionui::fo76::dailyops::Draw(report, palette, alpha);
    }
}

#include "styles/WheelCondition.h"

namespace fusionui::screens::wheel {
    void Draw(const Model& model, float alpha, const Thresholds& thresholds) {
        const MeterScope scope(model, thresholds);
        Draw(model, alpha);
    }

    void Draw(const Model& model, float alpha, const Thresholds& thresholds, std::span<const fo4::Hint> extra) {
        const ExtraHints hints(extra);
        Draw(model, alpha, thresholds);
    }

    void Draw(const Model& model, float alpha, const Thresholds& thresholds, std::span<const fo4::Hint> extra, const LowerMeters& lower) {
        const LowerScope scope(lower);
        Draw(model, alpha, thresholds, extra);
    }

    core::wheel::Facts FactsOf(const Model& model) {
        return fusionui::fo76::wheel::FactsOf(model);
    }

    Hit Pointed() { return styles::menus::WheelHit(); }

    void Draw(const Model& model, float alpha) {
        styles::menus::WheelHit() = {};
        const auto family = modern::theme::CurrentAppearance().family;
        if (model.radial && family == modern::theme::Family::Fallout76) return fusionui::fo76::wheel::Draw(model, alpha);
        if (model.radial) return styles::menus::DrawRadial(model, alpha);
        styles::menus::DrawWheel(model, alpha);
    }
}

namespace fusionui::screens::mainmenu {
    std::vector<core::mainmenu::Box> RowBoxes(const List& list) {
        if (NativeGameStyle()) return styles::menus::RowBoxes(list);
        return fusionui::fo76::mainmenu::RowBoxes(list);
    }

    ListResult DrawList(const List& list) {
        if (NativeGameStyle()) return styles::menus::DrawList(list);
        Fallback("Main menu");
        return fusionui::fo76::mainmenu::DrawList(list);
    }

    namespace {
        // The pause menu's: its 1920 x 1080 stage fitted to the screen.
        float PauseScale() {
            const auto& display = ImGui::GetIO().DisplaySize;
            return std::min(display.x / fo4::kFo76Stage.w, display.y / fo4::kFo76Stage.h);
        }
    }

    float RowHeight() {
        return (NativeGameStyle() ? styles::menus::RowHeight() : fusionui::fo76::mainmenu::RowHeight()) * PauseScale();
    }

    void DrawRow(ImVec2 at, float width, const Row& row, bool selected) {
        // The fo76 bar runs in from the screen edge: here it starts at the list's.
        ImGui::GetWindowDrawList()->PushClipRect({at.x, -FLT_MAX}, {FLT_MAX, FLT_MAX}, true);
        fo4::BeginRegion(at, PauseScale(), fo4::kFo76Stage);
        if (NativeGameStyle()) styles::menus::DrawRow(row, selected, width);
        else {
            Fallback("Main menu");
            fusionui::fo76::mainmenu::DrawRow(row, selected, width);
        }
        fo4::EndRegion();
        ImGui::GetWindowDrawList()->PopClipRect();
    }

    SettingsResult DrawSettings(const SettingsPage& page, const fo4::Nav& nav) {
        if (NativeGameStyle()) return styles::menus::DrawSettings(page, nav);
        Fallback("Settings");
        return fusionui::fo76::mainmenu::DrawSettings(page, nav);
    }

    void DrawLoading(const Loading& loading) {
        if (NativeGameStyle()) return styles::menus::DrawLoading(loading);
        Fallback("Loading");
        fusionui::fo76::mainmenu::DrawLoading(loading);
    }
}

extern "C" __declspec(dllexport) std::uint32_t FusionUI_ScreensLayout() { return fusionui::screens::kLayout; }
