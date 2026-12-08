#pragma once
#include "fusionui/screens/IconRun.h"
#include "fusionui/screens/Style.h"
#include "core/FavoritesWheel.h"

#include <array>
#include <format>
#include <string>
#include <vector>

namespace fusionui::screens::wheel {
    using core::wheel::Row;
    using core::wheel::State;

    inline bool UsesList(modern::theme::Family family) {
        using modern::theme::Family;
        return family == Family::Skyrim || family == Family::Fallout3 || family == Family::NewVegas;
    }

    struct Slot {
        std::string name;  // empty: an empty slot
        int count = 0;     // "(N)" after the name when > 1
        std::string icon;  // fusionui icon key (item.type.*), used when `runs` is empty
        std::vector<hud::IconRun> runs;  // the item's own silhouette; fitted to the icon box
        ImU32 tint = 0;                  // the art's category colour (FusionHUD [HUD] sIconColors); 0 = the ink
        bool equipped = false;
        bool leftHand = false;    // held in the left hand: "(Left Hand)" after the name
        bool toLeftHand = false;  // the Left Hand button puts it in the left hand, or takes it out
        std::string ammo;   // "10mm", shown as "10mm (120)"
        int ammoCount = 0;
        float condition = -1.0F;  // 0..2 of the CND meter; < 0 hides it
    };

    // The slot's name as the menus show it: "(N)" for a stack of several, "(Left Hand)" on the left hand's weapon.
    inline std::string Title(const Slot& slot)
    {
        return slot.name + (slot.count > 1 ? std::format(" ({})", slot.count) : "") + (slot.leftHand ? " (Left Hand)" : "");
    }

    struct Palette {
        ImU32 ink = IM_COL32(0xFF, 0xFF, 0xCB, 0xFF);     // icons, hotkeys, ammo, CND (cream at the default HUD colour; drawn under the HUD colour)
        ImU32 accent = IM_COL32(0xF5, 0xCB, 0x5B, 0xFF);  // title, selection outline and glow, tab
    };

    struct Model {
        std::array<Slot, core::wheel::kSlots> slots;
        State state;                   // selection, list, fades
        std::vector<Row> rows;         // quick inventory, sorted (core::wheel::SortRows)
        bool tent = false;             // survival tent hint
        bool change = true, inspect = true;
        std::string tab = "FAVORITES", listTitle = "QUICK INVENTORY", noItems = "NO ITEMS";
        Palette palette;
        // [Menus] sFavoritesLayout "wheel": the favorites wheel in the style's look; false is the style's standard favorites
        // menu (FO4's cross, Skyrim's list...).
        bool radial = false;
        // The wheel layout's wheels: their names (the tab ring), the one shown and the tab the pointer rests on.
        std::vector<std::string> wheels;
        int wheel = 0;
        int hoverTab = -1;
        bool renaming = false;  // `wheels[wheel]` is being typed; a caret follows it
        // A free mouse pointer picks slots and rows: what the selection scrolls must hold still under it.
        bool pointer = false;
    };

    // The facts core::wheel::Step needs, read off the model (its rows span stays valid while `model` lives).
    core::wheel::Facts FactsOf(const Model& model);

    // Draws the whole wheel; `alpha` fades it as a whole.
    void Draw(const Model& model, float alpha = 1.0F);

    // The slot and the quick inventory row under the mouse in this context's last Draw, -1 none.
    struct Hit {
        int slot = -1;
        int row = -1;
    };
    Hit Pointed();
}
