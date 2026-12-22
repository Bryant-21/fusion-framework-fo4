#pragma once
#include "fusionui/screens/RequirementCells.h"
#include "fusionui/screens/Inventory.h"
#include "fusionui/UiColors.h"
#include "styles/Frames.h"
#include "styles/Controls.h"
#include "core/IconRuns.h"
#include "core/SelectionArrow.h"

#include <span>
#include <string_view>

namespace fusionui::styles::inventory::parts {
    namespace view = fusionui::screens;
    using namespace hudDraw;
    using namespace controls;
    using modern::theme::Family;

    inline Family FamilyNow() { return modern::theme::CurrentAppearance().family; }
    inline bool Classic() { return FamilyNow() == Family::Fallout3 || FamilyNow() == Family::NewVegas; }

    inline void Condition(float x, float y, float width, float value, ImU32 ink) {
        frames::Bar(x, y, width, 4, std::min(value, 1.0F), Fade(ink, value > 1 ? 0.35F : 1.0F));
        if (value > 1) frames::Bar(x, y, width, 4, value - 1, ink);
    }

    inline void ItemIcon(std::span<const view::hud::IconRun> runs, std::string_view key, float cx, float cy, float size, ImU32 ink) {
        if (!runs.empty()) core::iconruns::DrawRuns(kit::Canvas(), runs, cx, cy, size, ink, [](float x, float y) { return At(x, y); });
        else if (!key.empty()) Icon(key, cx, cy, size, ink);
    }

    // The dark disc keeps it readable over the icon.
    inline void RadMark(float cx, float cy, float size, ImU32 color) {
        kit::Canvas()->AddCircleFilled(At(cx, cy), Px(size * 0.62F), IM_COL32(0, 0, 0, 170));
        Icon("damage.radiation", cx, cy, size, color);
    }
    inline float RadMarkSize(float icon) { return std::max(9.0F, icon * 0.5F); }

    inline void Stars(int count, float x, float y, float size, ImU32 ink) {
        for (int i = 0; i < count; ++i) Icon("legendary.star", x + i * (size + 2), y, size, ink);
    }

    inline void Stat(const view::StatRow& stat, float x, float y, float width, ImU32 ink) {
        const auto color = [](bool unmet) { return fusionui::screens::Delta{.text = {}, .good = !unmet}.Ink(); };
        if (stat.valueIcon.starts_with(requirements::prefix) &&
            requirements::Draw(
                stat.valueIcon, x + TextWidth(14, stat.label) + 6, x + width, 14.f,
                [](std::string_view t) { return TextWidth(14, t, true); },
                [&](float end, float sz, std::string_view t, bool unmet) {
                    Text(end, y + (14 - sz) / 2, sz, t, color(unmet), Align::Right, true);
                },
                [&](float cx, float sz, const auto &runs, bool unmet) { ItemIcon(runs, {}, cx, y + 9, sz, color(unmet)); })) {
            Text(x, y, 14, stat.label, ink, Align::Left, false);
            return;
        }
        const float label = stat.labelIcon.empty() ? x : x + 21;
        if (!stat.labelIcon.empty()) Icon(stat.labelIcon, x + 7, y + 9, 15, ink);
        Text(label, y, 14, stat.label, ink, Align::Left, false, width / 2 - (label - x));
        const int compare = std::clamp(stat.compare, -3, 3);
        // A workbench change sits at the row's end, the value left of it.
        const float delta = stat.delta.text.empty() ? 0 : TextWidth(14, stat.delta.text, true) + 6;
        if (delta > 0) Text(x + width, y, 14, stat.delta.text, stat.delta.Ink(), Align::Right, true);
        const float right = x + width - delta - std::abs(compare) * 8;
        Text(right, y, 14, stat.value, ink, Align::Right, true, width / 2 - 22);
        if (!stat.valueIcon.empty()) Icon(stat.valueIcon, right - std::min(TextWidth(14, stat.value), width / 2 - 22) - 12, y + 9, 15, ink);
        for (int i = 0; i < std::abs(compare); ++i) {
            const float cx = right + 5 + i * 8, cy = y + 8, sign = compare > 0 ? 1.0F : -1.0F;
            kit::Canvas()->AddTriangleFilled(At(cx - 3, cy + sign * 3), At(cx + 3, cy + sign * 3), At(cx, cy - sign * 3), ink);
        }
    }

    inline void Selection(Rect box, bool selected, bool focused, ImU32 ink, bool player) {
        if (selected) ink = uicolors::HighlightInk(ink);
        // Starfield's InvItem / InvCategory: every row sits on a flat plate (10%), the highlighted one at 40% while its list has focus, with no bar or outline.
        if (FamilyNow() == Family::Starfield) {
            Box(box.x, box.y, box.width, box.height - 2, modern::theme::Backing(IM_COL32(16, 27, 39, 0)));
            return Box(box.x, box.y, box.width, box.height - 2, Fade(ink, selected && focused ? 0.4F : 0.1F));
        }
        if (!selected) return;
        if (FamilyNow() == Family::Fallout4) {
            Box(box.x, box.y, box.width, box.height, Fade(ink, focused ? 1.0F : 0.45F));
            const float edge = player ? box.x + box.width : box.x, dir = player ? 1.0F : -1.0F;
            kit::Canvas()->AddTriangleFilled(At(edge, box.y), At(edge + dir * core::selection::kPoint, box.y + box.height / 2), At(edge, box.y + box.height), Fade(ink, focused ? 1.0F : 0.45F));
            const auto chevron = core::selection::ChevronStroke(edge, dir, box.y, box.y + box.height);
            for (const auto& p : chevron.points) kit::Canvas()->PathLineTo(At(p.x, p.y));
            kit::Canvas()->PathStroke(Fade(ink, focused ? 1.0F : 0.45F), ImDrawFlags_None, Px(chevron.thickness));
        } else if (FamilyNow() == Family::Skyrim) {
            // Skyrim's inventory lifts the selected row on a dark plate over a rule, which no other screen of its style does.
            Box(box.x, box.y, box.width, box.height, modern::theme::SchemeFill(IM_COL32(0, 0, 0, 160)));
            Line(box.x, box.y + box.height - 1, box.x + box.width, box.y + box.height - 1, Fade(ink, 0.65F));
        } else {
            frames::Highlight({box.x, box.y, box.width, box.height - 1}, Fade(ink, focused ? 1.0F : 0.45F));
        }
    }
}
