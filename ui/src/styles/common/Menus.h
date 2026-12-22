#pragma once
#include "fusionui/screens/Keypad.h"
#include "fusionui/screens/PhotoMode.h"
#include "fusionui/screens/MainMenu.h"
#include "fusionui/screens/DeathScreen.h"
#include "fusionui/screens/Wheel.h"
#include "fusionui/screens/DailyOps.h"

namespace fusionui::styles::menus {
    screens::KeypadOutcome Keypad(screens::KeypadModel& model);
    void PhotoMode(const screens::PhotoModeView& view);
    void PhotoMode(const screens::PhotoModeView& view, const screens::PhotoModeKeys& keys);
    std::vector<core::mainmenu::Box> RowBoxes(const screens::mainmenu::List& list);
    screens::mainmenu::ListResult DrawList(const screens::mainmenu::List& list);
    // screens::mainmenu::DrawRow's pause row: its height on the 1080-line stage, and the row in a region on that stage.
    float RowHeight();
    void DrawRow(const screens::mainmenu::Row& row, bool selected, float width);
    screens::mainmenu::SettingsResult DrawSettings(const screens::mainmenu::SettingsPage& page, const fo4::Nav& nav);
    void DrawLoading(const screens::mainmenu::Loading& loading);
    void DrawDeath(const screens::death::Model& model, float alpha);
    inline screens::wheel::Hit& WheelHit() { return common::ContextSlot<screens::wheel::Hit>(); }
    // The quick inventory's scroll: remembered under a free pointer, else it follows the selected row alone.
    struct QuickScroll { core::ListModel rows; };
    inline core::ListModel& QuickRows(const screens::wheel::Model& model) {
        auto& rows = common::ContextSlot<QuickScroll>().rows;
        if (!model.pointer) rows = {};
        return rows;
    }
    void DrawWheel(const screens::wheel::Model& model, float alpha);
    void QuickInventory(const screens::wheel::Model& model, float x, float width, ImU32 ink, ImU32 accent);
    void DrawRadial(const screens::wheel::Model& model, float alpha);
    int DrawDailyOps(const screens::hud::DailyOpsReport& report, const screens::hud::Palette& palette, float alpha);
}
