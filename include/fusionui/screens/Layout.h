#pragma once
#include "fusionframework/Require.h"
#include "fusionui/screens/ButtonHints.h"
#include "fusionui/screens/CampBuild.h"
#include "fusionui/screens/DailyOps.h"
#include "fusionui/screens/DeathScreen.h"
#include "fusionui/screens/HudPalette.h"
#include "fusionui/screens/Inventory.h"
#include "fusionui/screens/Keypad.h"
#include "fusionui/screens/MainMenu.h"
#include "fusionui/screens/PhotoMode.h"
#include "fusionui/screens/Wheel.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace fusionui::screens {
    // The screens functions read these structs straight from the calling plugin's memory, so a plugin built against
    // other layouts reads garbage: one more field in Panel moved TradeView::playerList and crashed the transfer window.
    // Every struct a screens function takes, returns or reaches through a span or pointer belongs here.
    inline constexpr std::array kSizes{
        sizeof(fo4::Nav), sizeof(fo4::Hint), sizeof(core::ListModel), sizeof(ButtonHint), sizeof(hud::IconRun),
        sizeof(hud::Palette), sizeof(hud::DailyOpsRank), sizeof(hud::DailyOpsUnlock), sizeof(hud::DailyOpsReport),
        sizeof(hud::DailyOpsRankPose), sizeof(death::Model), sizeof(wheel::Slot), sizeof(wheel::Palette), sizeof(wheel::Model),
        sizeof(wheel::Row), sizeof(wheel::State), sizeof(core::wheel::Facts), sizeof(ModalResult), sizeof(QuantityModal),
        sizeof(ConfirmModal), sizeof(ConfirmComponent), sizeof(ConfirmSource), sizeof(RepairOption), sizeof(RepairModal),
        sizeof(core::inventory::Quantity), sizeof(PhotoOverlay), sizeof(PhotoModeView), sizeof(KeypadModel), sizeof(KeypadOutcome),
        sizeof(camp::Palette), sizeof(camp::Category), sizeof(camp::Tile), sizeof(camp::CardRow), sizeof(camp::CardSection),
        sizeof(camp::Card), sizeof(camp::QuickOption), sizeof(camp::QuickMenu), sizeof(camp::BlueprintList),
        sizeof(camp::SettlementStat), sizeof(camp::Model), sizeof(camp::Input), sizeof(camp::Result), sizeof(camp::Layout),
        sizeof(camp::NavState), sizeof(core::camp::NavShape), sizeof(Delta), sizeof(StatRow), sizeof(ModEffect), sizeof(Effect),
        sizeof(Item), sizeof(ListResult), sizeof(Panel), sizeof(TabKeys), sizeof(TradeView), sizeof(PreviewSlot),
        sizeof(TradeResult), sizeof(WorkbenchRow), sizeof(StageRect), sizeof(WorkbenchLayout), sizeof(WorkbenchList),
        sizeof(PerkCard), sizeof(PaperDoll), sizeof(PipBoyView), sizeof(PipBoyResult), sizeof(mainmenu::RowArt), sizeof(mainmenu::Row),
        sizeof(mainmenu::List), sizeof(mainmenu::ListResult), sizeof(mainmenu::Setting), sizeof(mainmenu::SettingsPage),
        sizeof(mainmenu::SettingsResult), sizeof(mainmenu::Loading), sizeof(core::mainmenu::Box)};

    // FNV-1a over the sizes, in order.
    constexpr std::uint32_t LayoutId(std::span<const std::size_t> sizes) {
        std::uint32_t id = 2166136261u;
        for (const auto size : sizes) id = (id ^ static_cast<std::uint32_t>(size)) * 16777619u;
        return id;
    }
    inline constexpr std::uint32_t kLayout = LayoutId(kSizes);

    // For require::Check in place of kFramework: also refuses a FusionFramework.dll built with other screens layouts.
    inline constexpr fusionframework::require::Dll kRequire{fusionframework::require::kFramework.file,
        fusionframework::require::kFramework.versionExport, fusionframework::require::kFramework.download,
        fusionframework::require::kFramework.version, "FusionUI_ScreensLayout", kLayout};
}
