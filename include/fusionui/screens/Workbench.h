#pragma once
#include "fusionui/fo4/Style.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fusionui::screens::workbench {
    // One line of a recipe's cost: "Steel" and "40/80", red while the player is short.
    struct Requirement {
        std::string label, value;
        bool missing = false;
        std::string icon;  // an icon key before the label, e.g. "currency.caps"; empty: none
    };

    struct Recipe {
        std::string name;
        std::string detail;  // right of the name in the list; empty hides it
        bool enabled = true;  // a disabled recipe is dimmed and not crafted
        std::string status;   // over its requirements, e.g. why it cannot be made
        std::vector<Requirement> requirements;
        std::string description;
    };

    struct View {
        std::string title;   // over the list
        std::string corner;  // the corner plate; empty hides it
        std::string requirementsTitle = "REQUIRES";
        std::vector<Recipe> recipes;
        std::span<const fo4::Hint> hints;
    };

    struct Result {
        bool craft = false;  // accept or a click on the selected, enabled recipe
        bool back = false;   // cancel
        int hint = -1;       // the clicked hint
        // Where the selected recipe's model goes, for fusionframework::ModelPreview::Show: the screen's share from its top
        // left, and its size as a share of the screen's height.
        float previewX = 0, previewY = 0, previewSize = 0;
    };

    // One row of a recipe's stats box, as FO4's workbench lists an item's: `label` left, `value` (as shown, with its unit)
    // right. With `compared` the change from `before` to `amount` shows right of the value, as the workbench compares a
    // mod with what is fitted: "+12" or "-0.5", coloured better or worse by `higherIsBetter`.
    struct Stat {
        std::string label, value;
        double amount = 0;
        bool compared = false;
        double before = 0;
        bool higherIsBetter = true;
        int decimals = 0;  // of the change's text
        std::string icon;       // an icon key (fusionui/IconKeys.h) drawn before the value in its colour, e.g. "fuel.core"; empty: none
        std::string labelIcon;  // one before the label, as the workbench marks the ammo row ("stat.ammo")
    };

    // A compared stat's change; empty text: no change worth showing at `decimals`.
    struct Change {
        std::string text;
        bool better = true;
    };
    inline Change ChangeOf(const Stat& stat) {
        if (!stat.compared) return {};
        const double change = stat.amount - stat.before;
        const int decimals = std::max(0, stat.decimals);
        if (std::abs(change) < 0.5 * std::pow(10.0, -decimals)) return {};
        return {std::format("{:+.{}f}", change, decimals), (change > 0) == stat.higherIsBetter};
    }

    // The stats boxes of a View's recipes: `rows[i]` is recipes[i]'s, one stat a row; a recipe past the span's end or
    // with none has no box.
    struct Stats {
        std::string title = "STATS";
        std::span<const std::vector<Stat>> rows;
    };

    // A crafting bench, as FO4's chemistry and cooking stations: the recipes in a list on the left, the selected one's
    // requirements on the right, its model in the space between them (the caller draws it there), the hint bar. In the
    // current style, inside fo4::BeginMenu on fo4::kFo4Stage. Up and down (and the mouse) move `list`.
    Result Workbench(const View& view, fo4::ListModel& list, const fo4::Nav& nav);
    // The same, with the selected recipe's stats in a box of their own under the list (which keeps room for it).
    Result Workbench(const View& view, const Stats& stats, fo4::ListModel& list, const fo4::Nav& nav);
}
