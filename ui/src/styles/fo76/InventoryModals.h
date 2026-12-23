#pragma once
#include "fusionui/fo76/Theme.h"
#include "fusionui/screens/InventoryModals.h"

namespace fusionui::fo76 {
    using fusionui::screens::ModalResult;
    using fusionui::screens::QuantityModal;
    using fusionui::screens::ConfirmModal;
    using fusionui::screens::RepairOption;
    using fusionui::screens::RepairModal;
    using fusionui::screens::ConfirmSource;
    using fusionui::screens::RepairPress;
    ModalResult Quantity(const QuantityModal& modal, core::inventory::Quantity& quantity, const fo4::Nav& nav, const screens::QuantityTotal& total);
    int Confirm(const ConfirmModal& modal, int& selected, const fo4::Nav& nav);
    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav);
    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav, float threshold);

}
