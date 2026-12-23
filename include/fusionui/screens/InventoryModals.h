#pragma once
#include "fusionui/fo4/Style.h"
#include "core/InventoryRows.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::screens {
    // A modal's outcome this frame: `choice` 0 accepted, 1 cancelled, -1 still open.
    struct ModalResult {
        int choice = -1;
        bool changed = false;  // the quantity moved
    };

    // The quantity modal: header, value box and slider. Arrows / wheel step by one, bumpers and
    // Page Up / Down by Quantity::Step(), a click or drag on the track jumps.
    struct QuantityModal {
        std::string_view header = "SET QUANTITY";
        const char* accept = "ACCEPT";  // hint labels (C strings: the hint bar keeps the pointers)
        const char* cancel = "CANCEL";
        const char* max = "MAX";
        int maxValue = 0;  // what MAX (Q / L3) jumps to; 0 hides the button
        bool workbench = false;  // Fallout 76 style: the workbench's quantity modal, not the trade one
    };
    ModalResult Quantity(const QuantityModal& modal, core::inventory::Quantity& quantity, const fo4::Nav& nav);
    // A trade's total for the chosen count, under the slider, drawn like ConfirmModal's price and warning.
    // Its own argument, not QuantityModal fields: plugins built on older headers pass the shorter QuantityModal.
    struct QuantityTotal {
        std::string_view value;  // empty hides the line
        std::string_view currency = "currency.caps";
        std::string_view warning;
    };
    ModalResult Quantity(const QuantityModal& modal, core::inventory::Quantity& quantity, const fo4::Nav& nav, const QuantityTotal& total);

    // The purchase confirm: header ("CONFIRM PURCHASE" / "CONFIRM SALE"), the item, the price with its
    // currency icon, an optional warning and a button list (OK / CANCEL). Disabled buttons can't be chosen.
    struct ConfirmModal {
        std::string_view header;
        std::string_view item;
        std::string_view value;  // empty hides the price line
        std::string_view currency = "currency.caps";
        std::string_view warning;
        std::span<const char* const> buttons;
        int disabled = -1;  // index of a button that is shown greyed and can't be chosen
    };
    // Returns the chosen button, `buttons.size() - 1` on cancel, or -1 while open.
    int Confirm(const ConfirmModal& modal, int& selected, const fo4::Nav& nav);

    // A component line of the workbench confirm: "Steel (2/3)", "Steel (3)" when uncounted,
    // dimmed when the player has fewer than it needs; the favourite icon (FO4: tagged for search) and lock icon.
    struct ConfirmComponent {
        std::string name;
        std::uint32_t need = 1;
        std::uint32_t have = core::inventory::kUncounted;
        bool favorite = false;
        bool locked = false;
    };
    // The item the components come from or go into, "Desk Fan (2)", over its components.
    struct ConfirmSource {
        std::string name;
        std::uint32_t count = 1;
        std::vector<ConfirmComponent> components;
    };

    // The workbench confirm, for scrap, craft and repair. It is a
    // #111111 75 % panel at least 400 wide (content + 32), centred on the stage. It shows the question in 24 bold and an
    // optional subtitle. A repair also shows the condition now and after the selected option, the options and the
    // selected option's costs. Then come the component sources, which scroll past 400 tall (up / down when there are no
    // options, the wheel always), a notice, and the CONFIRM / alternate / CANCEL hints (Space / A, R / X, T / Y,
    // Tab / B).
    struct RepairOption {
        std::string label;   // "WORKBENCH REPAIR"
        std::string target;  // "100%"
        float after = 1.0F;  // condition after this repair, 0..2
        bool enabled = true;
        std::vector<std::string> costs;  // plain lines ("Steel (3)"), all dimmed with costsShort; `components` replaces them
        bool costsShort = false;
        std::vector<ConfirmComponent> components;
    };
    struct RepairModal {
        std::string_view header;    // the question: "REPAIR 10MM PISTOL", "Scrap Pipe Pistol?"
        std::string_view subtitle;  // empty hides it
        float before = 1.0F;        // condition now; < 0 hides the condition row (scrap, craft)
        std::span<const RepairOption> options;
        std::span<const ConfirmSource> sources;
        std::string_view notice;
        const char* confirm = "CONFIRM";
        const char* alt = nullptr;      // alternate button (R / X); null hides it
        const char* alt2 = nullptr;     // second alternate button (T / Y), e.g. "REPAIR KIT (n)"
        const char* cancel = "CANCEL";  // null: no cancel, as a repair failure shows
    };
    enum class RepairPress { None = -1, Confirm, Alt, Alt2, Cancel };
    // The button pressed this frame; `selected` is the chosen option (Confirm needs an enabled one when there are options).
    RepairPress ConfirmPanel(const RepairModal& modal, int& selected, const fo4::Nav& nav);
    // The repair confirm's answer: the chosen option, `options.size()` on cancel, or -1 while open.
    inline int Repair(const RepairModal& modal, int& selected, const fo4::Nav& nav) {
        switch (ConfirmPanel(modal, selected, nav)) {
            case RepairPress::Confirm: return selected;
            case RepairPress::Cancel: return static_cast<int>(modal.options.size());
            default: return -1;
        }
    }
}
