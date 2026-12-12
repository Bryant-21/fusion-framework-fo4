#include "fusionui/screens/Workbench.h"
#include "core/MenuSound.h"
#include "fusionui/UiColors.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/screens/Inventory.h"
#include "styles/Controls.h"
#include "styles/Frames.h"

#include <algorithm>

namespace fusionui::screens::workbench {
    namespace {
        using namespace styles::hudDraw;
        using namespace styles::controls;
        namespace frames = styles::frames;
        namespace theme = fo76::theme;

        // On the 720-line stage: the list on the left, the card on the right, the model between them.
        constexpr float kEdge = 40, kTop = 70, kBottom = 620, kListW = 420, kCardW = 380, kGap = 20;
        // Stat rows tighten down to kStatPitchMin to leave the list kMinRows.
        constexpr float kStatPitch = 26, kStatPitchMin = 18;
        constexpr int kMinRows = 5;
        constexpr float kChangeW = 70, kStatIcon = 18;
        constexpr float kPitch = 34, kRowH = 30, kText = 20, kSmall = 17, kLine = 24, kInset = 14, kRowsTop = 6, kFoot = 16;

        float TitleHeight() { return frames::ClassicFrame() ? 26.0F : 52.0F; }

        bool MouseMoved() {
            const auto& io = ImGui::GetIO();
            return io.MouseDelta.x != 0.0F || io.MouseDelta.y != 0.0F;
        }

        ImU32 Short(ImU32 ink) { return uicolors::Color(uicolors::Role::Warning, IM_COL32(255, 90, 70, 255)) | (ink & IM_COL32_A_MASK); }

        // Returns the clicked row, or -1. `reserve`: the height kept free under it (the stats box and its gap); `bottom`
        // gets the panel's bottom.
        int List(const View& view, fo4::ListModel& list, const fo4::Nav& nav, ImU32 ink, float reserve, float& bottomOut) {
            const float chrome = TitleHeight() + kRowsTop + kFoot;
            list.SetVisibleRows(std::max(1, static_cast<int>((kBottom - kTop - reserve - chrome) / kPitch + 0.01F)));
            list.SetCount(static_cast<int>(view.recipes.size()));
            if (nav.dy != 0) list.Move(nav.dy, true);
            // Nothing else on this screen scrolls, so the wheel needs no hover.
            const bool scrolled = list.Wheel(ImGui::GetIO().MouseWheel);
            const float rows = static_cast<float>(std::max(1, list.Last() - list.First())) * kPitch;
            const float top = frames::TitledPanel(kEdge, kTop, kListW, chrome + rows, view.title, ink, true) + kRowsTop;
            int clicked = -1;
            for (int i = list.First(); i < list.Last(); ++i) {
                const auto& recipe = view.recipes[static_cast<std::size_t>(i)];
                const Rect box{kEdge + kInset, top + static_cast<float>(i - list.First()) * kPitch, kListW - 2 * kInset, kRowH};
                if (Hover(box)) {
                    if (scrolled || MouseMoved()) list.Select(i);
                    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) clicked = i;
                }
                const bool selected = i == list.Selected();
                if (selected) frames::Highlight(box, recipe.enabled ? ink : Fade(ink, 0.35F));
                const ImU32 text = !recipe.enabled ? Fade(ink, 0.45F) : selected ? frames::OnHighlight(ink) : ink;
                const float y = TextTop(box.y, box.height, kText, false);
                const float detail = recipe.detail.empty() ? 0.0F : TextWidth(kText, recipe.detail, false) + 16;
                Text(box.x + 12, y, kText, recipe.name, text, Align::Left, false, box.width - 24 - detail);
                if (!recipe.detail.empty()) Text(box.x + box.width - 12, y, kText, recipe.detail, text, Align::Right, false);
            }
            // More rows scrolled out of view, as the workbench item list marks them.
            const float mid = kEdge + kListW / 2, bottom = top + rows + 4;
            bottomOut = top + rows + kFoot;
            if (list.First() > 0) kit::Canvas()->AddTriangleFilled(At(mid - 6, top), At(mid + 6, top), At(mid, top - 6), ink);
            if (list.Last() < list.Count()) kit::Canvas()->AddTriangleFilled(At(mid - 6, bottom), At(mid, bottom + 6), At(mid + 6, bottom), ink);
            return clicked;
        }

        // The selected recipe's name, status, requirements (a line each, red while short) and description.
        float CardHeight(const Recipe& recipe) {
            const float status = recipe.status.empty() ? 0.0F : kLine + 4;
            const float needs = recipe.requirements.empty() ? 0.0F : kLine * static_cast<float>(recipe.requirements.size() + 1) + 6;
            const float about = recipe.description.empty() ? 0.0F : kLine * 2;
            return TitleHeight() + kRowsTop + std::max(kLine, status + needs + about) + kFoot;
        }

        void Card(const View& view, const Recipe& recipe, float x, ImU32 ink) {
            const float width = kCardW, textW = width - 2 * kInset - 24;
            const float status = recipe.status.empty() ? 0.0F : kLine + 4;
            const float needs = recipe.requirements.empty() ? 0.0F : kLine * static_cast<float>(recipe.requirements.size() + 1) + 6;
            const float about = recipe.description.empty() ? 0.0F : kLine * 2;
            const float top = frames::TitledPanel(x, kTop, width, std::min(CardHeight(recipe), kBottom - kTop), recipe.name, ink, true) + kRowsTop;
            const float left = x + kInset + 12, right = x + width - kInset - 12;
            float y = top;
            if (status > 0) {
                Text(left, y, kSmall + 1, recipe.status, recipe.enabled ? ink : Short(ink), Align::Left, false, textW);
                y += status;
            }
            if (needs > 0) {
                const std::string caption = frames::Caption(view.requirementsTitle);
                Line(left, y + 9, right - TextWidth(14, caption, false) - 10, y + 9, Fade(ink, 0.5F));
                Text(right, y, 14, caption, Fade(ink, 0.7F), Align::Right, false);
                for (const auto& need : recipe.requirements) {
                    y += kLine;
                    const ImU32 line = need.missing ? Short(ink) : ink;
                    const float indent = need.icon.empty() ? 0.0F : kStatIcon + 6;
                    if (indent > 0) Icon(need.icon, left + kStatIcon / 2, y + kLine / 2 - 2, kStatIcon, line);
                    Text(left + indent, y, kSmall, need.label, line, Align::Left, false, textW - 80 - indent);
                    Text(right, y, kSmall, need.value, line, Align::Right, false);
                }
                y += kLine + 6;
            }
            if (about > 0) Text(left, y, 16, recipe.description, Fade(ink, 0.85F), Align::Left, false, textW);
        }

        float StatsHeight(std::size_t rows, float pitch) {
            return rows == 0 ? 0.0F : TitleHeight() + kRowsTop + pitch * static_cast<float>(rows) + kFoot;
        }

        // The stats box from `top`, as wide as the list: a shaded band a stat, its label left and value right; with any stat compared, a
        // column right of the values for the changes.
        void StatsBox(std::string_view title, std::span<const Stat> rows, float x, float top, float pitch, ImU32 ink) {
            const float y0 = frames::TitledPanel(x, top, kListW, StatsHeight(rows.size(), pitch), title, ink, true) + kRowsTop;
            const float left = x + kInset, width = kListW - 2 * kInset;
            const bool compared = std::ranges::any_of(rows, &Stat::compared);
            const float valueRight = left + width - 12 - (compared ? kChangeW : 0.0F);
            float y = y0;
            for (const auto& stat : rows) {
                Box(left, y + 1, width, pitch - 2, Fade(ink, 0.08F));
                const float text = TextTop(y, pitch, kSmall, false);
                const float indent = stat.labelIcon.empty() ? 0.0F : kStatIcon + 6;
                if (indent > 0) Icon(stat.labelIcon, left + 12 + kStatIcon / 2, y + pitch / 2, kStatIcon, ink);
                Text(left + 12 + indent, text, kSmall, stat.label, ink, Align::Left, false, valueRight - left - 100 - indent);
                Text(valueRight, text, kSmall, stat.value, ink, Align::Right, false);
                if (!stat.icon.empty())
                    Icon(stat.icon, valueRight - TextWidth(kSmall, stat.value, false) - 6 - kStatIcon / 2, y + pitch / 2, kStatIcon, ink);
                if (const auto change = ChangeOf(stat); !change.text.empty())
                    Text(left + width - 12, text, kSmall, change.text, screens::Delta{change.text, change.better}.Ink(), Align::Right, false);
                y += pitch;
            }
        }
    }

    Result Workbench(const View& view, fo4::ListModel& list, const fo4::Nav& nav) { return Workbench(view, Stats{}, list, nav); }

    Result Workbench(const View& view, const Stats& stats, fo4::ListModel& list, const fo4::Nav& nav) {
        const ImU32 ink = theme::MenuInk();
        const float stageW = kit::CurrentStage().w;
        Result result;
        // The stats box goes under the list, which keeps room for the tallest recipe's so it stays put as the selection moves.
        std::size_t most = 0;
        for (std::size_t i = 0; i < std::min(stats.rows.size(), view.recipes.size()); ++i) most = std::max(most, stats.rows[i].size());
        const float chrome = TitleHeight() + kRowsTop + kFoot;
        const float listLeast = chrome + kPitch * static_cast<float>(std::min<std::size_t>(kMinRows, view.recipes.size()));
        const float statPitch = std::clamp((kBottom - kTop - kGap - listLeast - chrome) / static_cast<float>(std::max<std::size_t>(1, most)), kStatPitchMin, kStatPitch);
        const float statsRoom = StatsHeight(most, statPitch);
        float listBottom = kTop;
        const int clicked = List(view, list, nav, ink, statsRoom > 0 ? statsRoom + kGap : 0.0F, listBottom);
        const int selected = list.Selected();
        // FO4's crafting lists play the focus sound when the selection moves (ExamineMenu's doSetSelectedIndex), not
        // when the menu opens: the first frame (or a new list) only notes where it is. A build plays the caller's own
        // crafting sound, as the engine plays the crafted item's.
        static const fo4::ListModel* lastList = nullptr;
        static int lastSelected = -1, lastFrame = -2;
        const int frame = ImGui::GetFrameCount();
        if (lastList == &list && lastFrame == frame - 1 && selected != lastSelected) core::menusound::Play(core::menusound::kFocus);
        lastList = &list, lastSelected = selected, lastFrame = frame;
        const Recipe* recipe = selected >= 0 && selected < static_cast<int>(view.recipes.size()) ? &view.recipes[static_cast<std::size_t>(selected)] : nullptr;
        const float cardX = stageW - kEdge - kCardW;
        if (recipe) {
            Card(view, *recipe, cardX, ink);
            if (selected < static_cast<int>(stats.rows.size()) && !stats.rows[static_cast<std::size_t>(selected)].empty())
                StatsBox(stats.title, stats.rows[static_cast<std::size_t>(selected)], kEdge, listBottom + kGap, statPitch, ink);
        }
        result.hint = ScreenHints(view.hints, ink);
        if (!view.corner.empty()) frames::MenuPlate(view.corner);
        // The open space between the list and the card.
        const float x0 = kEdge + kListW + kGap, x1 = cardX - kGap;
        const auto& io = ImGui::GetIO();
        const ImVec2 centre = At((x0 + x1) / 2, (kTop + kBottom) / 2);
        if (io.DisplaySize.x > 0 && io.DisplaySize.y > 0) {
            result.previewX = centre.x / io.DisplaySize.x;
            result.previewY = centre.y / io.DisplaySize.y;
            result.previewSize = Px(std::max(0.0F, std::min(kBottom - kTop, x1 - x0))) / io.DisplaySize.y;
        }
        result.craft = recipe && recipe->enabled && (nav.accept || clicked == selected);
        result.back = nav.cancel;
        if (result.back) core::menusound::Play(core::menusound::kCancel);
        return result;
    }
}
