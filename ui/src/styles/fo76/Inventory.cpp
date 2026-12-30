#include "fusionui/screens/RequirementCells.h"
#include "styles/ConditionLabel.h"
#include "styles/fo76/Inventory.h"
#include "fusionui/Icons.h"
#include "fusionui/modern/Theme.h"
#include "styles/Controls.h"
#include "styles/common/Inventory.h"
#include "kit/Localization.h"
#include "core/IconRuns.h"
#include "core/LineBreak.h"
#include "core/InventoryRows.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <string>
#include <vector>

namespace fusionui::fo76 {
    using fo4::Align;
    using fo4::Canvas;
    using fo4::Px;
    using fo4::Stage;
    using fo4::Text;
    using fo4::TextWidth;
    namespace inv = core::inventory;

    namespace {
        struct TradeInput {
            bool enabled{true}, wide{};
            float singleWidth{};
            std::string_view meterLabel;
            std::span<const float> thresholds;
            std::string_view priceLabel;
            bool priceHeading{};
        };
        constexpr ImU32 kBlack = IM_COL32(0, 0, 0, 255);

        void Rect(float x0, float y0, float x1, float y1, ImU32 color) { Canvas()->AddRectFilled(Stage(x0, y0), Stage(x1, y1), color); }

        // Pip-Boy art is authored white / grey and multiplied by the Pip-Boy colour.
        ImU32 Tint(ImU32 tint, float grey, float alpha = 1.0F) {
            const auto ch = [&](int shift) { return static_cast<ImU32>(static_cast<float>((tint >> shift) & 0xFF) * grey + 0.5F) << shift; };
            return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) |
                   static_cast<ImU32>(std::clamp(alpha, 0.0F, 1.0F) * 255.0F + 0.5F) << IM_COL32_A_SHIFT;
        }

        // 0 = the HUD colour; the Fallout 76 scheme uses its own default.
        ImU32 PipBoyTint(ImU32 tint) {
            if (theme::Scheme() == theme::ColorScheme::Fo76) return theme::kFo76DefaultHud;
            return tint ? tint : fo4::Fg();
        }

        void Icon(std::string_view key, float cx, float cy, float size, ImU32 tint) {
            if (!key.empty()) icons::Draw(Canvas(), key, Stage(cx, cy), Px(size), tint);
        }

        // The dark disc keeps it readable over the icon.
        void RadMark(float cx, float cy, float size, ImU32 color) {
            Canvas()->AddCircleFilled(Stage(cx, cy), Px(size * 0.62F), IM_COL32(0, 0, 0, 170));
            Icon("damage.radiation", cx, cy, size, color);
        }

        // Returns the x after the last star.
        float Stars(int count, float x, float cy, float size, float pitch, ImU32 tint, bool shadow) {
            for (int i = 0; i < count; ++i) {
                const float cx = x + size / 2 + static_cast<float>(i) * pitch;
                if (shadow) ShadowIcon("legendary.star", cx, cy, size, tint);
                else Icon("legendary.star", cx, cy, size, tint);
            }
            return x + (count > 0 ? static_cast<float>(count - 1) * pitch + size : 0.0F);
        }
        float StarsWidth(int count, float size, float pitch) { return count > 0 ? static_cast<float>(count - 1) * pitch + size : 0.0F; }

        bool Hovered(float x0, float y0, float x1, float y1) { return ImGui::IsMouseHoveringRect(Stage(x0, y0), Stage(x1, y1)); }

        bool MouseMoved() {
            const auto d = ImGui::GetIO().MouseDelta;
            return d.x != 0.0F || d.y != 0.0F;
        }

        std::string Upper(std::string_view text) {
            std::string out(text);
            for (auto& c : out) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return out;
        }

        float Slide(ImGuiID id, float target) {
            auto* storage = ImGui::GetStateStorage();
            float* value = storage->GetFloatRef(id, target);
            const float dt = std::min(ImGui::GetIO().DeltaTime, 0.1F);
            *value += (target - *value) * std::min(1.0F, dt * 14.0F);
            if (std::abs(target - *value) < 0.25F) *value = target;
            return *value;
        }

        struct ListBox {
            float x0, x1, top, pitch, rowH;
            int rows;
        };
        ListResult ListInput(const ListBox& b, int count, ListModel& model, bool focused, const Nav& nav) {
            ListResult result;
            model.SetVisibleRows(b.rows);
            model.SetCount(count);
            const int before = model.Selected();
            if (!common::ContextSlot<TradeInput>().enabled) return result;
            if (focused) {
                if (nav.dy != 0) model.Move(nav.dy, false);
                if (nav.accept && model.Selected() >= 0) result.activated = model.Selected();
            }
            const bool scrolled = Hovered(b.x0, b.top, b.x1, b.top + static_cast<float>(b.rows) * b.pitch) && model.Wheel(ImGui::GetIO().MouseWheel);
            for (int i = model.First(); i < model.Last(); ++i) {
                const float top = b.top + static_cast<float>(i - model.First()) * b.pitch;
                if (!Hovered(b.x0, top, b.x1, top + b.rowH)) continue;
                if (scrolled || MouseMoved()) model.Select(i);
                if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                    model.Select(i);
                    result.activated = i;
                }
            }
            result.selectionChanged = model.Selected() != before;
            return result;
        }

        // The list sits 12.6 in and at y 299.6; a row's plate is 443 x 35.4 from (2.6, -8.5), 13 rows with
        // 6.5 between them. Text 24 at 19.7; price 24 bold right at 423.6, currency icon 420.5..442.9.
        constexpr float kListDx = 12.6F, kListY = 299.6F, kTradeRowH = 35.4F, kTradePitch = 41.9F;
        constexpr int kTradeRows = 13;
        constexpr float kPanelTop = 227.0F, kPanelBottom = 909.3F, kPanelW = 473.4F;

        // The wide panels reach the tab bar's ends.
        float PanelWidth() {
            const auto& state = common::ContextSlot<TradeInput>();
            return state.singleWidth > 0 ? state.singleWidth : state.wide ? 664.0F : kPanelW;
        }
        float PanelX(Side side) {
            if (common::ContextSlot<TradeInput>().wide) return side == Side::Player ? 59.2F : 1857.7F - PanelWidth();
            return side == Side::Player ? 131.2F : 1314.7F;
        }
        float RowWidth() { return 445.9F + PanelWidth() - kPanelW; }

        using styles::inventory::HasHeader;

        float TradeRowHeight(float iconScale) { return std::max(kTradeRowH, 28.0F * iconScale + 7.4F); }

        ListBox TradeListBox(Side side, bool header = false, float iconScale = 1.0F) {
            const float x = PanelX(side) + kListDx;
            const float top = kListY - 8.5F + (header ? kTradePitch : 0.0F);
            const float rowH = TradeRowHeight(iconScale), pitch = rowH + kTradePitch - kTradeRowH;
            const float span = static_cast<float>(kTradeRows - 1) * kTradePitch + kTradeRowH - (header ? kTradePitch : 0.0F);
            return {x + 2.6F, x + RowWidth(), top, pitch, rowH, std::max(1, static_cast<int>((span - rowH) / pitch + 0.01F) + 1)};
        }

        // Three cells right-aligned at the row's end, left of a barter price.
        constexpr float kCellW = 52.0F;
        float CellWidth(const Panel& panel) {
            const auto count = panel.headings.size();
            return count <= 3 ? kCellW : std::clamp(220.0F / static_cast<float>(count), 38.0F, 46.0F);
        }
        // A fourth column takes its room from the price's, whose long amounts then shrink.
        bool TightPrice(std::size_t columns) { return columns > 3; }
        float CellsRight(float listX, float width, bool prices, std::size_t columns) {
            return listX + width - (!prices ? 7.9F : TightPrice(columns) ? 77.9F : 107.9F);
        }

        // The list text shrinks to fit before it is cut with "...".
        struct Fitted {
            std::string text;
            float size;
        };
        Fitted Fit(std::string_view s, float size, float width, bool bold) {
            constexpr float kMinScale = 0.72F;
            const float full = TextWidth(size, s, bold, -0.1F);
            if (full <= width) return {std::string(s), size};
            const float fitted = std::max(size * kMinScale, size * width / full);
            if (TextWidth(fitted, s, bold, -0.1F) <= width) return {std::string(s), fitted};
            const auto cut = [&](std::size_t chars) { return std::string(s.substr(0, inv::Utf8Prefix(s, chars))) + "..."; };
            std::size_t low = 0, high = inv::Utf8Length(s);
            while (low < high) {
                const auto middle = (low + high + 1) / 2;
                if (TextWidth(fitted, cut(middle), bold, -0.1F) <= width) low = middle;
                else high = middle - 1;
            }
            return {cut(low), fitted};
        }

        void TradeRow(float listX, float top, const Item& item, bool selected, bool prices, float width = 445.9F, float cellW = kCellW,
                      float rowH = kTradeRowH, float iconSize = 28.0F, std::string_view subtitle = {}, float threshold = 0.0F) {
            constexpr float kSubtitleH = 14.0F;
            const float y0 = subtitle.empty() ? top + (rowH - kTradeRowH) / 2 : top + std::max(0.0F, rowH - kTradeRowH - kSubtitleH) / 2 - 2.0F;
            const float cy = subtitle.empty() ? top + rowH / 2 : y0 + kTradeRowH / 2;
            if (selected) SelectionPlate(listX + 2.6F, top, listX + width, top + rowH);
            // The unavailable grey does not read on a plate in a bright HUD colour.
            const ImU32 ink = selected ? Tint(uicolors::OnHighlight(theme::DarkOnGold), 1.0F, item.disabled ? 0.8F : 1.0F) : item.disabled ? theme::Unavailable : theme::Hud(theme::Ink);
            const auto text = [&](float x, float size, std::string_view s, bool bold, Align align = Align::Left) {
                const float y = y0 + 2.5F + (24.0F - size) * 0.55F;
                if (selected) Text(x, y, size, s, ink, bold, -0.1F, align);
                else ShadowText(x, y, size, s, ink, bold, -0.1F, align);
            };
            const auto icon = [&](std::string_view key, float cx, float size, ImU32 tint) {
                if (selected) Icon(key, cx, cy, size, tint);
                else ShadowIcon(key, cx, cy, size, tint);
            };
            const inv::RowFlags flags{item.equipped, item.favorite, item.tagged, item.quest, item.setItem, item.setActive, item.locked};
            const auto lead = inv::LeadIcon(flags);
            if (lead == "item.equipped") Rect(listX + 8.7F, cy - 4.0F, listX + 16.6F, cy + 4.0F, ink);
            else icon(lead, listX + 12.6F, 16.0F, ink);

            float right = listX + width - 7.9F;
            float meterRight = listX + width - 27.9F;
            if (prices && item.value >= 0) {
                const auto price = std::to_string(item.value);
                const auto fitted = Fit(price, 24.0F, TightPrice(item.cells.size()) ? 45.0F : 1000.0F, true);
                text(listX + width - 27.9F, fitted.size, fitted.text, true, Align::Right);
                icon(item.currency, listX + width - 14.2F, 17.0F, ink);
                meterRight -= TextWidth(fitted.size, fitted.text, true, -0.1F);
                right = meterRight - 10.0F;
            }
            if (!item.cells.empty()) {
                float cellRight = CellsRight(listX, width, prices, item.cells.size());
                for (std::size_t c = item.cells.size(); c-- > 0; cellRight -= cellW) {
                    const auto cell = Fit(item.cells[c], std::min(20.0F, cellW * 0.45F), cellW - 6.0F, false);
                    text(cellRight, cell.size, cell.text, false, Align::Right);
                }
                right = meterRight = std::min(right, cellRight - 4.0F);
            }
            const bool meterColumn = !common::ContextSlot<TradeInput>().meterLabel.empty();
            if (meterColumn) right -= 116.0F;

            const auto label = inv::MakeRowLabel(item.name, item.count, item.legendaryStars);
            float x = listX + 19.7F;
            const bool itemIcon = !item.iconRuns.empty() || !item.iconKey.empty();
            if (itemIcon) {
                const ImU32 tint = item.iconTint != 0 && !selected ? item.iconTint : ink;
                if (!item.iconRuns.empty()) core::iconruns::DrawRuns(Canvas(), item.iconRuns, x + iconSize / 2, cy, iconSize, tint, Stage);
                else icon(item.iconKey, x + iconSize / 2, iconSize, tint);
                if (item.radBadge) {
                    const float mark = std::max(12.0F, iconSize * 0.5F);
                    RadMark(x + iconSize - mark / 2, cy + iconSize / 2 - mark / 2, mark, item.radBadge);
                }
                x += iconSize + 6.0F;
            }
            const float nameMark = item.radBadge && !itemIcon ? 22.0F : 0.0F;
            const float keyWidth = item.favorite && !item.favoriteKey.empty() ? TextWidth(18.0F, item.favoriteKey, false, -0.1F) + 2.0F : 0.0F;
            const auto trailing = inv::TrailingIcons(flags);
            const float tail = (label.stars > 0 ? 5.0F + StarsWidth(label.stars, 13.0F, 15.0F) : 0.0F) + (item.unique ? 20.0F : 0.0F) +
                               TextWidth(24.0F, label.suffix, false, -0.1F) + 15.0F + 24.0F * static_cast<float>(trailing.size()) + nameMark +
                               keyWidth;
            const auto name = Fit(label.name, 24.0F, std::max(24.0F, right - x - tail), false);
            if (!subtitle.empty()) {
                const auto line = Fit(subtitle, 17.0F, std::max(24.0F, right - x - 4.0F), false);
                const ImU32 dim = Tint(ink, 1.0F, 0.75F * static_cast<float>(ink >> IM_COL32_A_SHIFT & 0xFF) / 255.0F);
                if (selected) Text(x, y0 + kTradeRowH - 5.0F, line.size, line.text, dim, false, -0.1F);
                else ShadowText(x, y0 + kTradeRowH - 5.0F, line.size, line.text, dim, false, -0.1F);
            }
            text(x, name.size, name.text, false);
            x += TextWidth(name.size, name.text, false, -0.1F);
            if (label.stars > 0) x = Stars(label.stars, x + 5.0F, cy, 13.0F, 15.0F, ink, !selected);
            if (item.unique) {
                icon("item.unique", x + 12.0F, 16.0F, ink);
                x += 20.0F;
            }
            if (!label.suffix.empty()) {
                text(x, 24.0F, label.suffix, false);
                x += TextWidth(24.0F, label.suffix, false, -0.1F);
            }
            if (nameMark > 0) {
                RadMark(x + 4.0F + 7.0F, cy, 14.0F, item.radBadge);
                x += nameMark;
            }
            // Icons start 15 after the text, 10 apart.
            x += 15.0F;
            for (const auto key : trailing) {
                icon(key, x + 7.0F, 14.0F, ink);
                x += 14.0F + 10.0F;
                if (key == "item.favorite" && keyWidth > 0) {
                    text(x - 8.0F, 18.0F, item.favoriteKey, false);
                    x += keyWidth;
                }
            }
            // The condition bar sits 6 left of the price. shortcut: without a price the bar right-aligns to the price column.
            if (item.rowMeter >= 0.0F) {
                if (meterColumn)
                    ConditionMeter(meterRight - 109, cy - 7.5F, item.rowMeter, 0.625F,
                                   {theme::MeterBack, selected ? ink : theme::Hud(theme::Gold), ink}, threshold);
                else ConditionMeter(meterRight - 6.0F - 160.0F, cy - 12.0F, item.rowMeter);
            }
        }

        void TradeHeader(Side side, const Panel& panel, bool prices, ListResult& result) {
            const float listX = PanelX(side) + kListDx, y0 = kListY - 8.5F, cy = y0 + kTradeRowH / 2;
            const ImU32 ink = theme::Hud(theme::Ink);
            const bool input = common::ContextSlot<TradeInput>().enabled;
            float searchRight = listX + RowWidth() - 7.9F;
            const auto heading = [&](int index, std::string_view text, float right, float width, bool center) {
                const bool sorted = index == panel.sortedHeading;
                const bool hover = input && Hovered(right - width, y0, right, y0 + kTradeRowH);
                const auto label = Fit(text, 18.0F, width - (sorted ? 16.0F : 4.0F), true);
                const ImU32 color = hover || sorted ? theme::Hud(theme::Gold) : ink;
                // Tracked like the tab bar so the T's bar clears the W of "WT" at this size.
                constexpr float track = 0.7F;
                const float length = TextWidth(label.size, label.text, true, track);
                const float edge = center ? right - (width - length - (sorted ? 12.0F : 0.0F)) / 2 : right;
                ShadowText(edge, cy - label.size * 0.6F, label.size, label.text, color, true, track, Align::Right);
                if (sorted) {
                    const float ax = edge - length - 9.0F, h = panel.descending ? 4.0F : -4.0F;
                    Canvas()->AddTriangleFilled(Stage(ax - 5.0F, cy - h), Stage(ax + 5.0F, cy - h), Stage(ax, cy + h), color);
                }
                if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) result.heading = index;
            };
            const auto& context = common::ContextSlot<TradeInput>();
            float right = CellsRight(listX, RowWidth(), prices, panel.headings.size());
            if (prices && context.priceHeading && (!panel.headings.empty() || !context.meterLabel.empty())) {
                const float priceRight = listX + RowWidth() - 7.9F;
                heading(kPriceHeading, context.priceLabel.empty() ? std::string_view(localization::Text("Value")) : context.priceLabel, priceRight,
                        priceRight - right - 4.0F, false);
            }
            for (std::size_t c = panel.headings.size(); c-- > 0; right -= CellWidth(panel))
                heading(static_cast<int>(c), panel.headings[c], right, CellWidth(panel), false);
            if (!panel.headings.empty() || !context.meterLabel.empty()) searchRight = right - 4.0F;
            if (!context.meterLabel.empty()) {
                heading(kConditionHeading, context.meterLabel, searchRight - 9, 100, true);
                searchRight -= 116;
            }
            if (!panel.pager.empty()) {
                const float w = TextWidth(18.0F, panel.pager, true) + 8.0F;
                const bool hover = input && Hovered(searchRight - w, y0, searchRight, y0 + kTradeRowH);
                ShadowText(searchRight - 4.0F, cy - 11.0F, 18.0F, panel.pager, hover ? theme::Hud(theme::Gold) : ink, true, 0.0F, Align::Right);
                if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) result.pager = true;
                searchRight -= w + 6.0F;
            }
            if (!panel.search) return;
            const float x0 = listX + 4.0F, x1 = std::max(x0 + 60.0F, searchRight), fy0 = y0 + 3.0F, fy1 = y0 + kTradeRowH - 3.0F;
            Rect(x0, fy0, x1, fy1, modern::theme::SchemeFill(IM_COL32(0, 0, 0, 200)));
            Canvas()->AddRect(Stage(x0, fy0), Stage(x1, fy1), ink, 0.0F, 0, std::max(1.0F, Px(1.5F)));
            styles::inventory::SearchInput(side, panel, Stage(x0, fy0), Stage(x1, fy1), nullptr, Px(20.0F), Px(6.0F), ink, theme::Unavailable, input);
        }

        void TradeFooter(Side side, const Panel& panel) {
            // Weight and currency: 21 bold, letter spacing 0.2, with their icons.
            const float x0 = PanelX(side), x1 = x0 + PanelWidth();
            if (!panel.weight.empty()) {
                ShadowIcon("item.weight", x0 + 24.2F, 881.9F, 15.6F, theme::Hud(theme::Ink));
                ShadowText(x0 + 35.2F, 869.0F, 21.0F, panel.weight, theme::Hud(theme::Ink), true, 0.2F);
            }
            if (!panel.currencyAmount.empty()) {
                ShadowIcon(panel.currency, x1 - 26.6F, 883.0F, 24.0F, theme::Hud(theme::Ink));
                ShadowText(x1 - 42.8F, 869.0F, 21.0F, panel.currencyAmount, theme::Hud(theme::Ink), true, 0.2F, Align::Right);
            }
            if (!panel.footnote.empty())
                ShadowText((x0 + x1) / 2, 871.0F, 18.0F, panel.footnote, theme::Hud(theme::Ink), true, 0.2F, Align::Center);
        }

        // Rows 277 x 33.4 with no gap at 20 % #070707 inside a 289-wide box; a 37.7 header strip with
        // "ITEM STATS" (24 bold gold). Label 24 at 6.1 in, value right 7.3 from the edge, comparison 35 out.
        constexpr float kCardW = 289.0F, kRowW = 277.0F, kCardRowH = 33.4F, kCardHeader = 37.7F, kCardPad = 10.0F;
        constexpr float kCardText = 24.0F;

        struct CardBox {
            float left, right, firstRow, pitch = kCardRowH;
            [[nodiscard]] float RowTop(int i) const { return firstRow + static_cast<float>(i) * pitch; }
            // Where a row's content starts: on the bench, level with the centre list's text.
            [[nodiscard]] float ContentTop(int i) const { return RowTop(i) + (pitch > kCardRowH ? (pitch - kTradeRowH) / 2 : 0.0F); }
        };

        // `width` in stage units, measured by fo4::Text at `size`.
        std::vector<std::string> Wrap(std::string_view text, float size, float width, bool bold = false, float spacing = 0.0F) {
            const auto parts = core::linebreak::Lines(text, width, [&](const char* a, const char* b) {
                return TextWidth(size, {a, static_cast<std::size_t>(b - a)}, bold) + spacing;
            });
            return {parts.begin(), parts.end()};
        }

        CardBox DrawCardBox(float centerX, float bottom, int rows, float extra, float pitch, float pad, std::string_view title) {
            const float top = bottom - pad - static_cast<float>(rows) * pitch - kCardHeader - 1.0F - extra;
            Window(centerX - kCardW / 2, top, centerX + kCardW / 2, bottom);
            Rect(centerX - kCardW / 2 + 1.9F, top + 1.0F, centerX + kCardW / 2 - 1.9F, top + 1.0F + kCardHeader, modern::theme::SchemeFill(theme::CardHeader));
            ShadowText(centerX, top + 1.0F + 6.0F, 24.0F, title.empty() ? std::string_view(localization::Text("ITEM STATS")) : title, theme::Hud(theme::Gold), true, -0.4F, Align::Center);
            const CardBox box{centerX - kRowW / 2, centerX + kRowW / 2, top + 1.0F + kCardHeader + extra, pitch};
            for (int i = 0; i < rows; ++i) Rect(box.left, box.RowTop(i), box.right, box.RowTop(i) + pitch - 2.0F, theme::CardRow);
            return box;
        }

        void StatLine(const CardBox& box, float top, const StatRow& row) {
            float labelX = box.left + 6.1F;
            const float textY = top + 2.5F, cy = top + kCardRowH / 2;
            const auto color = [](bool unmet) { return fusionui::screens::Delta{.text = {}, .good = !unmet}.Ink(); };
            if (row.valueIcon.starts_with(requirements::prefix) &&
                requirements::Draw(
                    row.valueIcon, labelX + TextWidth(kCardText, row.label) + 9, box.right - 7.3F, kCardText,
                    [](std::string_view t) { return TextWidth(kCardText, t); },
                    [&](float end, float sz, std::string_view t, bool unmet) {
                        ShadowText(end, textY + (kCardText - sz) / 2, sz, t, color(unmet), false, 0.f, Align::Right);
                    },
                    [&](float cx, float sz, const auto &runs, bool unmet) {
                        core::iconruns::DrawRuns(Canvas(), runs, cx, cy, sz, color(unmet), Stage);
                    })) {
                ShadowText(labelX, textY, kCardText, row.label, theme::Hud(theme::Ink));
                return;
            }
            if (!row.labelIcon.empty()) {
                ShadowIcon(row.labelIcon, labelX + 9.0F, cy, 18.0F, theme::Hud(theme::Ink));
                labelX += 22.0F;
            }
            // The change is 50 wide and right-aligned, takes the value's place, and the
            // value steps left of it. It grows wider when the change needs it ("+139" overruns 50 in FO4's fonts).
            const float deltaWidth = row.delta.text.empty() ? 0.0F : std::max(50.0F, TextWidth(kCardText, row.delta.text) + 8.0F);
            if (!row.delta.text.empty()) ShadowText(box.right - 7.3F, textY, kCardText, row.delta.text, row.delta.Ink(), false, 0.0F, Align::Right);
            const float valueRight = box.right - 7.3F - deltaWidth;
            // A long value (a plugin's file name) shrinks to leave the label up to half the row.
            const float labelRoom = std::min(TextWidth(kCardText, row.label) + 8.0F, (box.right - box.left) / 2);
            const auto value = Fit(row.value, kCardText, valueRight - labelX - labelRoom - (row.valueIcon.empty() ? 8.0F : 25.0F), false);
            ShadowText(valueRight, textY + (kCardText - value.size) / 2, value.size, value.text, theme::Hud(theme::Ink), false, 0.0F, Align::Right);
            const float iconX = valueRight - TextWidth(value.size, value.text) - 14.0F;
            if (!row.valueIcon.empty()) ShadowIcon(row.valueIcon, iconX, cy, 22.0F, theme::Hud(theme::Ink));
            // Inside the row, left of the value, clear of the workbench's centre panel.
            const float marksRight = row.valueIcon.empty() ? iconX + 6.0F : iconX - 17.0F;
            if (row.compare != 0)
                ShadowText(marksRight, textY, kCardText, inv::CompareMarks(row.compare), row.compare > 0 ? theme::Hud(theme::Ink) : theme::Unavailable,
                           false, 0.0F, Align::Right);
            // The label shrinks to fit so a long ammo name clears its value.
            const float labelRight = row.compare != 0 ? marksRight - TextWidth(kCardText, inv::CompareMarks(row.compare)) : marksRight;
            const auto label = Fit(row.label, kCardText, labelRight - 8.0F - labelX, false);
            ShadowText(labelX, textY + (kCardText - label.size) / 2, label.size, label.text, theme::Hud(theme::Ink));
        }

        void ModsPanel(std::span<const Effect> mods) {
            // Inspect: a shaded panel 1323.7..1613.9 x 519.7..930.2, "CURRENT MODS" 24 bold
            // gold at 524.7 with no plate, then mod rows (text 24) on the bench's row lines.
            Window(1323.7F, 519.7F, 1613.9F, 930.2F);
            Rect(1323.7F + 1.9F, 519.7F + 1.0F, 1613.9F - 1.9F, 519.7F + 1.0F + kCardHeader, modern::theme::SchemeFill(theme::CardHeader));
            ShadowText(1468.8F, 526.7F, 24.0F, localization::Text("CURRENT MODS"), theme::Hud(theme::Gold), true, -0.4F, Align::Center);
            constexpr float kLeft = 1331.1F, kPitch = fusionui::screens::kWorkbenchRowPitch;
            for (std::size_t i = 0; i < mods.size(); ++i) {
                const float line = fusionui::screens::kWorkbenchRightRows.y0 + static_cast<float>(i) * kPitch;
                if (line + kPitch > fusionui::screens::kWorkbenchRightRows.y1) break;
                Rect(kLeft, line, kLeft + kRowW, line + kPitch - 2.0F, theme::CardRow);
                const float top = line + (kPitch - kTradeRowH) / 2;
                ShadowText(kLeft + 11.5F, top + 2.5F, 24.0F, mods[i].text, theme::Hud(theme::Ink), false, -0.1F);
                Stars(mods[i].stars, kLeft + 11.5F + TextWidth(24.0F, mods[i].text, false, -0.1F) + 8.0F, top + kCardRowH / 2, 13.0F, 15.0F,
                      theme::Hud(theme::Ink), true);
            }
        }

        // An item without mods: CURRENT MODS' panel, sized to its text, with the item's header and description.
        void AboutPanel(std::string_view header, std::string_view description) {
            constexpr float kLeft = 1323.7F, kRight = 1613.9F, kTop = 519.7F, kLine = 24.0F * 1.15F;
            const auto lines = Wrap(description, 24.0F, kRight - kLeft - 24.0F);
            const float textTop = kTop + (header.empty() ? 10.0F : kCardHeader + 12.0F);
            const float bottom = std::min(930.2F, textTop + static_cast<float>(lines.size()) * kLine + 12.0F);
            Window(kLeft, kTop, kRight, bottom);
            if (!header.empty()) {
                Rect(kLeft + 1.9F, kTop + 1.0F, kRight - 1.9F, kTop + 1.0F + kCardHeader, modern::theme::SchemeFill(theme::CardHeader));
                const auto title = Fit(Upper(header), 24.0F, kRight - kLeft - 16.0F, true);
                ShadowText((kLeft + kRight) / 2, kTop + 7.0F, title.size, title.text, theme::Hud(theme::Gold), true, -0.4F, Align::Center);
            }
            for (std::size_t i = 0; i < lines.size(); ++i) {
                const float y = textTop + static_cast<float>(i) * kLine;
                if (y + kLine > bottom) break;
                ShadowText(kLeft + 12.0F, y, 24.0F, lines[i], theme::Hud(theme::Ink));
            }
        }

        // Each effect's text in the lines `width` asks for, its stars and icon (`iconRoom`) after the last.
        std::vector<Effect> WrapEffects(std::span<const Effect> effects, float size, float width, bool bold, float spacing, float starRadius,
                                        float starPitch, float iconRoom) {
            std::vector<Effect> lines;
            for (const auto& e : effects) {
                const float marks = (e.stars > 0 ? 8.0F + StarsWidth(e.stars, starRadius, starPitch) : 0.0F) + (e.icon.empty() ? 0.0F : iconRoom);
                const auto wrapped = Wrap(e.text, size, width - marks, bold, spacing);
                for (std::size_t i = 0; i < wrapped.size(); ++i) {
                    const bool last = i + 1 == wrapped.size();
                    lines.push_back({.text = wrapped[i], .stars = last ? e.stars : 0, .icon = last ? e.icon : std::string{}, .inactive = e.inactive});
                }
            }
            return lines;
        }

        // Item name 36 bold gold (spacing -0.4) at 36.8; the legendary description 24 #FFFFCB centred from 79. A recipe's
        // description can be pages long: it ends above the workbench's unlock count (483.6).
        void TitleBlock(std::string_view name, int stars, bool unique, std::span<const Effect> effects) {
            constexpr float kTitle = 36.0F;
            const float titleW = TextWidth(kTitle, name, true, -0.4F);
            ShadowText(960.0F, 38.8F, kTitle, name, theme::Hud(theme::Gold), true, -0.4F, Align::Center);
            if (!name.empty()) {
                const float end = Stars(stars, 960.0F + titleW / 2 + 14.0F, 38.8F + 22.0F, 22.0F, 26.0F, theme::Hud(theme::Gold), true);
                if (unique) ShadowIcon("item.unique", (stars > 0 ? end : 960.0F + titleW / 2) + 22.0F, 38.8F + 22.0F, 28.0F, theme::Hud(theme::Gold));
            }
            constexpr std::size_t kMaxLines = 13;
            auto lines = WrapEffects(effects, 24.0F, 1200.0F, false, 0.0F, 14.0F, 16.0F, 28.0F);
            if (lines.size() > kMaxLines) {
                lines.resize(kMaxLines);
                lines.back().text += "...";
            }
            float y = 81.0F;
            for (const auto& e : lines) {
                const float w = TextWidth(24.0F, e.text), sw = StarsWidth(e.stars, 14.0F, 16.0F);
                const float starsEnd = w + (e.stars > 0 ? 8.0F + sw : 0.0F);
                const float left = 960.0F - (starsEnd + (e.icon.empty() ? 0.0F : 28.0F)) / 2;
                const ImU32 ink = e.inactive ? theme::Unavailable : theme::Hud(theme::Ink);
                ShadowText(left, y, 24.0F, e.text, ink);
                Stars(e.stars, left + w + 8.0F, y + 15.0F, 14.0F, 16.0F, ink, true);
                if (!e.icon.empty()) ShadowIcon(e.icon, left + starsEnd + 18.0F, y + 15.0F, 22.0F, ink);
                y += 29.0F;
            }
        }

        void SearchField(float x0, float y0, float x1, float y1, const std::string& text, const std::string& hint, bool active) {
            constexpr float kSize = 20.0F;
            const ImU32 ink = theme::Hud(theme::Ink);
            Rect(x0, y0, x1, y1, modern::theme::SchemeFill(IM_COL32(0, 0, 0, 200)));
            Canvas()->AddRect(Stage(x0, y0), Stage(x1, y1), ink, 0.0F, 0, std::max(1.0F, Px(1.5F)));
            auto shown = text.empty() ? hint : text;
            while (!shown.empty() && TextWidth(kSize, shown, false, -0.1F) > x1 - x0 - 14.0F) shown.erase(0, inv::Utf8Prefix(shown, 1));
            Text(x0 + 6.0F, (y0 + y1) / 2 - kSize * 0.6F, kSize, shown, text.empty() ? theme::Unavailable : ink, false, -0.1F);
            if (active && std::fmod(ImGui::GetTime(), 1.0) < 0.5) {
                const float caret = x0 + 7.0F + (text.empty() ? 0.0F : TextWidth(kSize, shown, false, -0.1F));
                Rect(caret, y0 + 5.0F, caret + 1.5F, y1 - 5.0F, ink);
            }
        }

        // Craft mod: the centre panel 640.5..1282.4 x 519.7..930.1 round the item list, the header (24 bold gold,
        // upper case) at 657.9, 527.4 and the unlocked-mods line over it at 483.6; the right panel 1323.7..1613.9 with its
        // slots label, as the inspect screen's CURRENT MODS.
        void WorkbenchScreen(const fusionui::screens::WorkbenchLayout& layout) {
            TitleBlock(layout.title, layout.stars, false, layout.lines);
            if (!layout.unlocked.empty())
                ShadowText(961.5F, 483.6F, 24.0F, layout.unlocked, theme::Hud(theme::Ink), false, 0.0F, Align::Center);
            Window(640.5F, 519.7F, 1282.4F, 930.1F);
            // The header band: #111414 at 95 % over the body's 85 %, the 67 % layer that makes up the difference.
            Rect(640.5F, 519.7F, 1282.4F, 519.7F + 40.25F, modern::theme::SchemeFill(IM_COL32(0x11, 0x14, 0x14, 170)));
            ShadowText(657.9F, 527.4F, 24.0F, Upper(layout.header), theme::Hud(theme::Gold), true, -0.4F, Align::Left);
            constexpr float kRightTop = 519.7F, kRightBottom = 930.2F, kRightMid = 1468.8F;
            Window(kRightMid - kCardW / 2, kRightTop, kRightMid + kCardW / 2, kRightBottom);
            Rect(kRightMid - kCardW / 2 + 1.9F, kRightTop + 1.0F, kRightMid + kCardW / 2 - 1.9F, kRightTop + 1.0F + kCardHeader, modern::theme::SchemeFill(theme::CardHeader));
            ShadowText(kRightMid, kRightTop + 7.0F, 24.0F, Upper(layout.rightHeader), theme::Hud(theme::Gold), true, -0.4F, Align::Center);
            constexpr auto kRows = fusionui::screens::kWorkbenchRightRows;
            const CardBox box{kRightMid - kRowW / 2, kRightMid + kRowW / 2, kRows.y0, fusionui::screens::kWorkbenchRowPitch};
            const int bands = static_cast<int>((kRows.y1 - kRows.y0) / box.pitch);
            for (int i = 0; i < bands; ++i) Rect(box.left, box.RowTop(i), box.right, box.RowTop(i) + box.pitch - 2.0F, theme::CardRow);
            for (int i = 0; i < std::min(bands, static_cast<int>(layout.rightRows.size())); ++i) {
                const auto& row = layout.rightRows[static_cast<std::size_t>(i)];
                TradeRow(layout.rightX, box.RowTop(i) + (box.pitch - kTradeRowH) / 2, row.item, row.selected, false, layout.rightWidth);
            }
            CornerPlate(layout.corner, kTradeCorner);
        }

        // Mod effects: one row of entries centred in
        // 307.9..1613.9 with its text top at 950.6. The value and stat texts are 24; the stat sits 5 past the value and
        // an entry is 25 wider than its two texts (a text-only one 10). Shrunk to fit when wider than the row.
        void ModEffectsBar(std::span<const fusionui::screens::ModEffect> effects) {
            constexpr float kSize = 24.0F, kLeft = 307.9F, kRight = 1613.9F, kTop = 950.6F;
            float total = 0.0F;
            for (const auto& e : effects)
                total += e.value.text.empty() ? TextWidth(kSize, e.label) + 10.0F : TextWidth(kSize, e.value.text) + TextWidth(kSize, e.label) + 25.0F;
            if (total <= 0.0F) return;
            const float scale = std::min(1.0F, (kRight - kLeft) / total), size = kSize * scale;
            float x = (kLeft + kRight - total * scale) / 2;
            for (const auto& e : effects) {
                if (!e.value.text.empty()) {
                    ShadowText(x, kTop, size, e.value.text, e.value.Ink());
                    x += TextWidth(size, e.value.text) + 5.0F * scale;
                }
                ShadowText(x, kTop, size, e.label, theme::Hud(theme::Ink));
                x += TextWidth(size, e.label) + (e.value.text.empty() ? 10.0F : 20.0F) * scale;
            }
        }

        constexpr float kPipListX = 42.5F, kPipListY = 163.8F, kPipRowH = 40.4F, kPipPitch = 45.4F;
        constexpr int kPipRows = 9;

        void PipRow(const Item& item, float top, bool selected, ImU32 tint, float x = kPipListX) {
            // Plate -2.4..487.4 x 40.4; text 28 at 24.2; equip square 11 x 11 at 8.6.
            const float cy = top + kPipRowH / 2;
            if (selected) Rect(x - 2.4F, top, x + 487.4F, top + kPipRowH, Tint(tint, item.disabled ? 0.5F : 1.0F));
            const ImU32 ink = selected ? kBlack : Tint(tint, item.disabled ? 0.5F : 1.0F);
            const inv::RowFlags flags{item.equipped, item.favorite, item.tagged, item.quest, item.setItem, item.setActive, item.locked};
            const auto lead = inv::LeadIcon(flags);
            if (lead == "item.equipped") Rect(x + 8.6F, cy - 5.5F, x + 19.6F, cy + 5.5F, ink);
            else Icon(lead, x + 14.2F, cy, 22.0F, ink);
            const auto label = inv::MakeRowLabel(item.name, item.count, item.legendaryStars);
            float tx = x + 24.2F;
            Text(tx, top + 3.0F, 28.0F, label.name, ink);
            tx += TextWidth(28.0F, label.name);
            if (label.stars > 0) tx = Stars(label.stars, tx + 6.0F, cy, 16.0F, 18.0F, ink, false);
            if (item.unique) {
                Icon("item.unique", tx + 15.0F, cy, 20.0F, ink);
                tx += 26.0F;
            }
            if (!label.suffix.empty()) {
                Text(tx, top + 3.0F, 28.0F, label.suffix, ink);
                tx += TextWidth(28.0F, label.suffix);
            }
            if (item.radBadge) {
                RadMark(tx + 14.0F, cy, 18.0F, item.radBadge);
                tx += 26.0F;
            }
            tx += 15.0F;
            for (const auto key : inv::TrailingIcons(flags)) {
                Icon(key, tx + 10.0F, cy, 20.0F, ink);
                tx += 20.0F + 10.0F;
                if (key == "item.favorite" && !item.favoriteKey.empty()) {
                    Text(tx - 8.0F, top + 8.0F, 22.0F, item.favoriteKey, ink);
                    tx += TextWidth(22.0F, item.favoriteKey) + 2.0F;
                }
            }
        }

        void ScrollArrow(float x, float y, bool up, ImU32 color) {
            const ImVec2 p[3]{Stage(x, up ? y + 14.0F : y), Stage(x + 7.0F, up ? y : y + 14.0F), Stage(x + 14.0F, up ? y + 14.0F : y)};
            Canvas()->AddTriangleFilled(p[0], p[1], p[2], color);
        }

        // Item card: stat rows 242 x 33.4 (#333, opaque, tinted) right edge at 795,
        // growing up from 595.4; label 28 regular, value 28 bold; it has no heading or picture.
        // Paper doll at (676.4, 255) scale 0.98: every paperdoll.* icon shares one square frame
        // (centre (-0.65, -1.75), side 230.1 in the doll's units); resist icons and 18 pt values.
        void DrawPaperDoll(const PaperDoll& doll, ImU32 tint) {
            constexpr float kScale = 0.98F, kCx = 676.4F - 0.65F * kScale, kCy = 255.0F - 1.75F * kScale, kSide = 230.1F * kScale;
            const ImU32 ink = Tint(tint, 1.0F);
            const char* base = doll.base == PaperDoll::Base::VaultSuit ? "paperdoll.vaultsuit"
                               : doll.base == PaperDoll::Base::Clothes ? "paperdoll.clothes"
                                                                        : "paperdoll.body";
            Icon(base, kCx, kCy, kSide, Tint(tint, 0.3F));
            const std::array<std::pair<bool, const char*>, 8> parts{{{doll.torso, "paperdoll.torso"}, {doll.rightArm, "paperdoll.arm.right"},
                {doll.leftArm, "paperdoll.arm.left"}, {doll.rightLeg, "paperdoll.leg.right"}, {doll.leftLeg, "paperdoll.leg.left"},
                {doll.goggles, "paperdoll.goggles"}, {doll.helmet, "paperdoll.helmet"}, {doll.gasMask, "paperdoll.gasmask"}}};
            for (const auto& [shown, key] : parts)
                if (shown) Icon(key, kCx, kCy, kSide, ink);
            struct Entry { float iconX, iconY, textX, textY; int value; };
            const std::array<Entry, 6> entries{{{664.5F, 127.3F, 676.4F, 115.2F, doll.head},
                {588.9F, 203.0F, 600.8F, 190.9F, doll.rightArmResist}, {734.5F, 203.3F, 746.4F, 191.2F, doll.leftArmResist},
                {588.8F, 301.2F, 600.6F, 289.1F, doll.rightLegResist}, {731.6F, 300.9F, 743.5F, 288.9F, doll.leftLegResist},
                {660.4F, 377.1F, 672.3F, 365.0F, doll.chest}}};
            for (const auto& e : entries) {
                Icon(doll.resistIcon, e.iconX, e.iconY, 18.0F * kScale, ink);
                Text(e.textX + 2.0F, e.textY + 2.0F, 18.0F * kScale, std::to_string(e.value), ink);
            }
        }

        void PipCard(const Item& item, ImU32 tint, bool mini = false) {
            constexpr float kRight = 795.1F, kBottom = 595.4F, kW = 242.1F, kPitch = 35.4F;
            struct Row {
                std::string label, value, icon;
                int compare = 0;
                int kind = 0;  // 0 stat, 1 condition, 2 legendary
            };
            std::vector<Row> rows;
            if (item.legendaryStars > 0) rows.push_back({localization::Text("Legendary"), {}, {}, 0, 2});
            if (item.condition >= 0.0F) rows.push_back({fusionui::styles::ConditionLabel(), {}, {}, 0, 1});
            for (const auto& s : item.stats) rows.push_back({s.label, s.value, s.valueIcon, s.compare, 0});
            if (item.weight >= 0.0F) rows.push_back({localization::Text("Weight"), inv::FormatNumber(item.weight), {}, 0, 0});
            if (item.value >= 0) rows.push_back({localization::Text("Value"), std::to_string(item.value), item.currency, 0, 0});
            // The scroll mask: 300 tall, or 200 under the paper doll.
            const int shown = std::min<int>(static_cast<int>(rows.size()), mini ? 5 : 8);
            const ImU32 ink = Tint(tint, 1.0F);
            for (int i = 0; i < shown; ++i) {
                const auto& r = rows[static_cast<std::size_t>(i)];
                const float top = kBottom - static_cast<float>(shown - i) * kPitch;
                Rect(kRight - kW, top, kRight, top + 33.4F, Tint(tint, 0.2F));
                Text(kRight - kW + 5.5F, top + 2.0F, 28.0F, r.label, ink);
                if (r.kind == 1) {
                    ConditionMeter(kRight - 166.4F, top + 4.7F, item.condition, 1.0F, {kBlack, Tint(tint, item.condition > 1 ? 0.6F : 0.9F), ink});
                } else if (r.kind == 2) {
                    const float w = StarsWidth(item.legendaryStars, 18.0F, 20.0F);
                    Stars(item.legendaryStars, kRight - 5.7F - w, top + 16.7F, 18.0F, 20.0F, ink, false);
                } else {
                    Text(kRight - 5.7F, top + 2.0F, 28.0F, r.value, ink, true, 0.0F, Align::Right);
                    if (!r.icon.empty()) Icon(r.icon, kRight - 5.7F - TextWidth(28.0F, r.value, true) - 16.0F, top + 16.7F, 24.0F, ink);
                }
                if (r.compare != 0) Text(kRight + 10.0F, top + 2.0F, 28.0F, inv::CompareMarks(r.compare), ink);
            }
            if (static_cast<int>(rows.size()) > shown) ScrollArrow(556.5F, 602.4F, false, ink);
            if (mini) return;
            float y = kBottom - static_cast<float>(shown) * kPitch - 8.0F - static_cast<float>(item.effects.size()) * 26.0F;
            for (const auto& e : item.effects) {
                const ImU32 lineInk = e.inactive ? Tint(ink, 0.5F) : ink;
                const float iw = e.icon.empty() ? 0.0F : 22.0F;
                const float left = kRight - kW / 2 - (TextWidth(20.0F, e.text) + iw) / 2;
                Text(left, y, 20.0F, e.text, lineInk);
                if (iw > 0) Icon(e.icon, left + TextWidth(20.0F, e.text) + 13.0F, y + 12.0F, 16.0F, lineInk);
                y += 26.0F;
            }
        }
    }

    int PanelRowAtMouse(Side side, const Panel& panel, const ListModel& model) {
        const auto box = TradeListBox(side, HasHeader(panel), panel.iconScale);
        for (int i = model.First(); i < model.Last(); ++i) {
            const float top = box.top + static_cast<float>(i - model.First()) * box.pitch;
            if (Hovered(box.x0, top, box.x1, top + box.rowH)) return i;
        }
        return -1;
    }

    ListResult SingleInventoryPanel(const Panel& panel, std::span<const Item> items, ListModel& model, const Nav& nav,
                                    float width, std::string_view meterLabel, std::span<const float> thresholds, bool interactive, std::string_view priceLabel) {
        auto& input = common::ContextSlot<TradeInput>();
        const auto saved = input;
        input = {interactive, true, std::clamp(width, 664.0F, 1000.0F), meterLabel, thresholds, priceLabel, true};
        const auto result = fusionui::fo76::InventoryPanel(Side::Player, panel, items, model, true, nav, true);
        input = saved;
        return result;
    }

    ListResult InventoryPanel(Side side, const Panel& panel, std::span<const Item> items, ListModel& model, bool focused,
                              const Nav& nav, bool prices) {
        const float x0 = PanelX(side);
        Window(x0, kPanelTop, x0 + PanelWidth(), kPanelBottom);
        ShadowText(x0 + 10.7F, 233.8F, 34.0F, Upper(panel.title), focused ? theme::Hud(theme::Gold) : theme::Unavailable, true, 0.2F);
        const bool header = HasHeader(panel);
        const auto box = TradeListBox(side, header, panel.iconScale);
        const float headerTop = kListY - 8.5F;
        // Every row slot, empty ones too, sits on its own faint band.
        if (header) Rect(box.x0, headerTop, box.x1, headerTop + kTradeRowH, theme::CardRow);
        for (int i = 0; i < box.rows; ++i) {
            const float top = box.top + static_cast<float>(i) * box.pitch;
            Rect(box.x0, top, box.x1, top + box.rowH, theme::CardRow);
        }
        ListResult header_;
        if (header) TradeHeader(side, panel, prices, header_);
        auto result = ListInput(box, static_cast<int>(items.size()), model, focused, nav);
        result.heading = header_.heading;
        result.pager = header_.pager;
        for (int i = model.First(); i < model.Last(); ++i) {
            const float top = box.top + static_cast<float>(i - model.First()) * box.pitch;
            TradeRow(x0 + kListDx, top, items[static_cast<std::size_t>(i)], focused && i == model.Selected(), prices, RowWidth(), CellWidth(panel), box.rowH,
                     28.0F * panel.iconScale, {}, static_cast<std::size_t>(i) < common::ContextSlot<TradeInput>().thresholds.size()
                         ? common::ContextSlot<TradeInput>().thresholds[static_cast<std::size_t>(i)] : 0.0F);
            if (!focused && i == model.Selected())
                Canvas()->AddRect(Stage(box.x0, top), Stage(box.x1, top + box.rowH), Tint(theme::Hud(theme::Gold), 1.0F, 0.5F), 0.0F, 0, std::max(1.0F, Px(1.5F)));
        }
        if (const auto columns = !panel.headings.empty() ? panel.headings.size() : items.empty() ? 0 : items.front().cells.size();
            panel.columnDividers && columns > 0) {
            const float bottom = box.top + static_cast<float>(box.rows - 1) * box.pitch + box.rowH;
            for (std::size_t c = 1; c <= columns; ++c) {
                const float x = CellsRight(x0 + kListDx, RowWidth(), prices, columns) - static_cast<float>(c) * CellWidth(panel);
                Rect(x, header ? headerTop : box.top, x + 1.0F, bottom, Tint(theme::Hud(theme::Ink), 1.0F, 0.25F));
            }
        }
        // shortcut: the scroll arrows sit centred in the gaps above the first and below the last row plate.
        const float mid = x0 + PanelWidth() / 2 - 9.6F;
        if (model.First() > 0) ScrollArrow(mid, 275.0F, true, theme::Hud(theme::Ink));
        if (model.Last() < static_cast<int>(items.size())) ScrollArrow(mid, 836.0F, false, theme::Hud(theme::Ink));
        TradeFooter(side, panel);
        return result;
    }

    int TabBar(std::span<const std::string> tabs, int selected, std::span<const bool> enabled, std::string_view leftKey, std::string_view rightKey,
               const screens::TabKeys& keys) {
        // Tab bar: backer 59.2..1857.7 x 61.3..115.8 (#111114, 75 %), labels 18.75 bold #FFFFCB (empty
        // tabs #566167), a gold selector with a glow (strength 0.5) that slides to the selected tab, bumper
        // hints at 96 and 1799.5.
        constexpr float kTop = 61.3F, kBottom = 115.8F, kSize = 18.75F, kLabelY = 77.0F;
        // Tracking keeps Roboto Condensed Bold caps apart at small sizes (E against L smeared at 1440p).
        constexpr float kTrack = 0.7F;
        Rect(59.2F, kTop, 1857.7F, kBottom, modern::theme::Backdrop(theme::TabBack));
        const int count = static_cast<int>(tabs.size());
        const auto on = [&](int i) { return enabled.empty() || (static_cast<std::size_t>(i) < enabled.size() && enabled[static_cast<std::size_t>(i)]); };
        const float pitch = std::min(200.0F, 1520.0F / static_cast<float>(std::max(count, 1)));
        const auto centre = [&](int i) { return 960.0F + (static_cast<float>(i) - static_cast<float>(count - 1) / 2) * pitch; };
        int chosen = -1;
        if (selected >= 0 && selected < count) {
            const auto label = Upper(tabs[static_cast<std::size_t>(selected)]);
            const float cx = Slide(ImGui::GetID("##fo76-tab-x"), centre(selected));
            const float half = Slide(ImGui::GetID("##fo76-tab-w"), TextWidth(kSize, label, true, kTrack) / 2 + 20.0F);
            SelectionPlate(cx - half, 66.0F, cx + half, 111.0F, 0.5F);
        }
        for (int i = 0; i < count; ++i) {
            const auto label = Upper(tabs[static_cast<std::size_t>(i)]);
            const float cx = centre(i), half = TextWidth(kSize, label, true, kTrack) / 2 + 20.0F;
            const bool hover = on(i) && Hovered(cx - half, kTop, cx + half, kBottom);
            if (i == selected) Text(cx, kLabelY, kSize, label, uicolors::OnHighlight(theme::DarkOnGold), true, kTrack, Align::Center);
            else ShadowText(cx, kLabelY, kSize, label, !on(i) ? theme::Unavailable : hover ? theme::Hud(theme::Gold) : theme::Hud(theme::Ink), true, kTrack, Align::Center);
            if (hover && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) chosen = i;
        }
        if (common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD) {
            if (keys.previousPad != common::kNoPad) common::PadGlyph(Canvas(), Stage(108.0F, 88.5F), Px(13.5F), keys.previousPad, theme::Hud(theme::Ink));
            if (keys.nextPad != common::kNoPad) common::PadGlyph(Canvas(), Stage(1812.0F, 88.5F), Px(13.5F), keys.nextPad, theme::Hud(theme::Ink));
        } else {
            ShadowText(96.1F, 74.0F, 26.0F, leftKey, theme::Hud(theme::Ink));
            ShadowText(1822.0F, 74.0F, 26.0F, rightKey, theme::Hud(theme::Ink), false, 0.0F, Align::Right);
        }
        if (count > 0) {
            const auto step = [&](int dir) {
                for (int n = 1; n <= count; ++n) {
                    const int i = ((selected + dir * n) % count + count) % count;
                    if (on(i)) return i;
                }
                return selected;
            };
            if (ImGui::GetIO().WantTextInput) return -1;
            const auto pressed = [](ImGuiKey key, std::uint32_t pad) {
                return (key != ImGuiKey_None && ImGui::IsKeyPressed(key, false)) || common::PadPressed(pad);
            };
            if (pressed(keys.previousKey, keys.previousPad)) chosen = step(-1);
            if (pressed(keys.nextKey, keys.nextPad)) chosen = step(1);
        }
        return chosen == selected ? -1 : chosen;
    }

    float ItemCard(const Item& item, float centerX, float bottom, CardLook look) {
        return fusionui::fo76::ItemCard(item, centerX, bottom, look, 0.0F);
    }

    float ItemCard(const Item& item, float centerX, float bottom, CardLook look, float threshold) {
        return TitledItemCard(item, centerX, bottom, threshold, {}, look);
    }

    float TitledItemCard(const Item& item, float centerX, float bottom, float threshold, std::string_view title, CardLook look) {
        const bool legendary = item.legendaryStars > 0, condition = item.condition >= 0.0F;
        const bool weight = item.weight >= 0.0F, value = item.value >= 0;
        const int rows = (legendary ? 1 : 0) + (condition ? 1 : 0) + static_cast<int>(item.stats.size()) + (weight ? 1 : 0) + (value ? 1 : 0);
        // Description: word-wrapped, its background textHeight + 5 tall, above the rows.
        constexpr float kLine = kCardText * 1.15F;
        const auto lines = item.description.empty() ? std::vector<std::string>{} : Wrap(item.description, kCardText, kRowW - 12.2F);
        const float extra = lines.empty() ? 0.0F : static_cast<float>(lines.size()) * kLine + 5.0F;
        const bool bench = look == CardLook::Inspect;
        const auto box = DrawCardBox(centerX, bottom, rows, extra, bench ? fusionui::screens::kWorkbenchRowPitch : kCardRowH,
                                     bench ? bottom - fusionui::screens::kWorkbenchCentreRows.y1 : kCardPad, title);
        if (!lines.empty()) {
            const float top = box.firstRow - extra;
            Rect(box.left, top, box.right, box.firstRow, theme::CardRow);
            for (std::size_t i = 0; i < lines.size(); ++i)
                ShadowText(box.left + 6.1F, top + 2.5F + static_cast<float>(i) * kLine, kCardText, lines[i], theme::Hud(theme::Ink));
        }
        int r = 0;
        if (legendary) {
            const float top = box.ContentTop(r++);
            ShadowText(box.left + 6.1F, top + 2.5F, kCardText, localization::Text("Legendary"), theme::Hud(theme::Ink));
            const float w = StarsWidth(item.legendaryStars, 14.0F, 16.0F);
            Stars(item.legendaryStars, box.right - 7.3F - w, top + kCardRowH / 2, 14.0F, 16.0F, theme::Hud(theme::Ink), true);
        }
        if (condition) {
            const float top = box.ContentTop(r++);
            ShadowText(box.left + 6.1F, top + 2.5F, kCardText, fusionui::styles::ConditionLabel(), theme::Hud(theme::Ink));
            ConditionMeter(box.left + 108.2F, top + 4.2F, item.condition, threshold);
        }
        for (const auto& stat : item.stats) StatLine(box, box.ContentTop(r++), stat);
        if (weight) StatLine(box, box.ContentTop(r++), {localization::Text("Weight"), inv::FormatNumber(item.weight), {}, {}, 0, item.weightDelta});
        if (value) StatLine(box, box.ContentTop(r++), {localization::Text("Value"), std::to_string(item.value), {}, item.currency, 0, item.valueDelta});
        return box.firstRow - extra - kCardHeader - 2.0F;
    }

    float EffectLines(std::span<const Effect> effects, float centerX, float bottom, float maxWidth) {
        // 22 bold #FFFFCB, centred, letter spacing 0.2.
        constexpr float kSize = 22.0F, kPitch = 28.0F;
        constexpr float kIcon = 20.0F, kIconGap = 6.0F;
        const auto lines = WrapEffects(effects, kSize, maxWidth, true, 0.2F, 13.0F, 15.0F, kIconGap + kIcon);
        const float top = bottom - static_cast<float>(lines.size()) * kPitch;
        float y = top;
        for (const auto& e : lines) {
            const float w = TextWidth(kSize, e.text, true, 0.2F), sw = StarsWidth(e.stars, 13.0F, 15.0F);
            const float iw = e.icon.empty() ? 0.0F : kIconGap + kIcon;
            const float starsEnd = w + (e.stars > 0 ? 8.0F + sw : 0.0F);
            const float left = centerX - (starsEnd + iw) / 2;
            const ImU32 ink = e.inactive ? theme::Unavailable : theme::Hud(theme::Ink);
            ShadowText(left, y, kSize, e.text, ink, true, 0.2F);
            Stars(e.stars, left + w + 8.0F, y + 14.0F, 13.0F, 15.0F, ink, true);
            if (!e.icon.empty()) ShadowIcon(e.icon, left + starsEnd + kIconGap + kIcon / 2, y + 14.0F, kIcon, ink);
            y += kPitch;
        }
        return top;
    }

    TradeResult TradeMenu(const TradeView& v, const Nav& navIn) {
        return fusionui::fo76::TradeMenu(v, navIn, nullptr, 0.0F, false);
    }

    TradeResult TradeMenu(const TradeView& v, const Nav& navIn, const Item* card, float threshold, bool priceHeading) {
        auto& input = common::ContextSlot<TradeInput>();
        const bool wasEnabled = input.enabled;
        input.enabled = input.enabled && v.interactive;
        input.wide = styles::inventory::WideLists(v);
        input.priceHeading = priceHeading;
        TradeResult result;
        result.column = v.column;
        // While a search field has the keyboard, typed letters are text, not list / panel navigation.
        const Nav nav = ImGui::GetIO().WantTextInput ? Nav{} : navIn;
        if (v.interactive && nav.dx != 0) result.column = nav.dx < 0 ? 0 : 1;
        const auto caption = [](ImGuiKey key) { return key == ImGuiKey_None ? std::string{} : std::string(ImGui::GetKeyName(key)) + ")"; };
        result.tab = fusionui::fo76::TabBar(v.tabs, v.tab, v.tabEnabled, caption(v.tabKeys.previousKey), caption(v.tabKeys.nextKey), v.tabKeys);
        auto& playerList = *v.playerList;
        auto& otherList = *v.otherList;
        const bool prices = v.kind == TradeKind::Barter;
        result.player = fusionui::fo76::InventoryPanel(Side::Player, v.player, v.playerItems, playerList, result.column == 0, nav, prices);
        result.other = fusionui::fo76::InventoryPanel(Side::Other, v.other, v.otherItems, otherList, result.column == 1, nav, prices);
        if (result.player.selectionChanged || result.player.activated >= 0) result.column = 0;
        if (result.other.selectionChanged || result.other.activated >= 0) result.column = 1;

        const auto& items = result.column == 0 ? v.playerItems : v.otherItems;
        const int selected = (result.column == 0 ? playerList : otherList).Selected();
        if (selected >= 0 && selected < static_cast<int>(items.size())) {
            const auto& item = card ? *card : items[static_cast<std::size_t>(selected)];
            const float top = fusionui::fo76::ItemCard(item, 960.4F, 909.6F, CardLook::Trade, card ? threshold : 0.0F);
            const float left = PanelX(Side::Player) + PanelWidth(), right = PanelX(Side::Other);
            const float textTop = fusionui::fo76::EffectLines(item.effects, 957.1F, top - 12.0F, right - left - 30.0F);
            // One size for every item; only a card tall enough to reach the model shrinks it.
            const float size = std::clamp(textTop - 160.0F, 100.0F, 260.0F);
            const auto at = fo4::Stage(960.4F, 150.0F + size / 2);
            const auto display = ImGui::GetIO().DisplaySize;
            result.preview = screens::PreviewSlot{at.x / display.x, at.y / display.y, std::min(1.0F, fo4::Px(size) / display.y)};
        }
        CornerPlate(v.corner, kTradeCorner);
        if (v.interactive) result.hint = styles::controls::ScreenHints(v.hints, theme::Hud(theme::Ink));
        styles::inventory::Balance(v.balance, 640, 614, theme::Hud(theme::Ink));
        if (!v.status.empty()) ShadowText(960, 925, 26, v.status, theme::Hud(theme::Ink), false, 0, Align::Center);
        if (!v.interactive) { result.tab = result.hint = -1; }
        input.wide = input.priceHeading = false;
        input.enabled = wasEnabled;
        return result;
    }

    int InspectCard(const Item& item, std::span<const Hint> hints) {
        return fusionui::fo76::InspectCard(item, hints, 0.0F);
    }

    int InspectCard(const Item& item, std::span<const Hint> hints, float threshold) {
        // Card (#181C1D box) centred on 457 down to 929.8; CURRENT MODS panel on the right.
        TitleBlock(item.name, item.legendaryStars, item.unique, item.effects);
        if (item.iconKey == screens::kInspectVaultBoy) {
            const auto* box = screens::kInspectVaultBoyBox;
            Window(box[0] * 1.5F, box[1] * 1.5F, (box[0] + box[2]) * 1.5F, (box[1] + box[3]) * 1.5F);
        }
        const bool about = item.mods.empty() && !item.description.empty();
        auto card = item;
        card.iconKey.clear();
        if (about) {
            card.description.clear();
            card.typeLine.clear();
        }
        fusionui::fo76::ItemCard(card, 457.2F, 929.8F, CardLook::Inspect, threshold);
        if (!item.mods.empty()) ModsPanel(item.mods);
        else if (about) AboutPanel(item.typeLine, item.description);
        CornerPlate(localization::Text("Inspect"), kTradeCorner);
        return styles::controls::ScreenHints(hints, theme::Hud(theme::Ink));
    }

    ModalResult PipBoyQuantity(std::string_view header, inv::Quantity& q, const Nav& nav, ImU32 tint) {
        // Page units: black box 315.7..561.2 x 247.9..455.9 with a 2 px frame
        // (317.15..559.15 x 249..455) whose top edge is two bracket lines around the header (38 bold, centred on
        // 437.6 from 217.5); the count 60 bold from 270; slider frame 347.6..529.6 x 351..370, #333 fill from
        // 348.7, a 5 x 32 marker at the value, arrows 338.15..347.65 and 529.3..538.8.
        const ImU32 ink = Tint(PipBoyTint(tint), 1.0F);
        auto* list = Canvas();
        ModalResult result;
        list->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 150));
        Rect(315.7F, 247.9F, 561.2F, 455.9F, kBlack);
        const float line = Px(2.0F);
        list->AddLine(Stage(317.15F, 249.0F), Stage(317.15F, 455.0F), ink, line);
        list->AddLine(Stage(317.15F, 455.0F), Stage(559.15F, 455.0F), ink, line);
        list->AddLine(Stage(559.15F, 455.0F), Stage(559.15F, 249.0F), ink, line);
        const auto title = Upper(header);
        const float w = TextWidth(38.0F, title, true), textLeft = 341.65F + (200.0F - w) / 2;
        list->AddLine(Stage(318.15F, 250.05F), Stage(textLeft - 9.0F, 250.05F), ink, line);
        list->AddLine(Stage(textLeft + w + 3.5F, 250.05F), Stage(558.45F, 250.05F), ink, line);
        Text(437.6F, 217.5F, 38.0F, title, ink, true, 0.0F, Align::Center);
        Text(437.6F, 270.0F, 60.0F, std::to_string(q.value), ink, true, 0.0F, Align::Center);

        constexpr float kFill0 = 348.7F, kFill1 = 527.5F;
        const float at = kFill0 + (kFill1 - kFill0) * q.Fraction();
        Rect(kFill0, 351.0F, at, 368.0F, Tint(PipBoyTint(tint), 0.2F));
        list->AddRect(Stage(347.6F, 351.0F), Stage(529.6F, 370.0F), ink, 0.0F, 0, line);
        list->AddTriangleFilled(Stage(347.65F, 350.9F), Stage(338.15F, 360.4F), Stage(347.65F, 369.9F), ink);
        list->AddTriangleFilled(Stage(529.3F, 369.9F), Stage(538.8F, 360.4F), Stage(529.3F, 350.9F), ink);
        Rect(at - 2.5F, 343.8F, at + 2.5F, 375.8F, ink);

        int delta = nav.dx;
        const int step = q.Step(), jump = std::max(q.maximum / 4, 1);
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) delta += step;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) delta -= step;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadR2)) delta += jump;
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadL2)) delta -= jump;
        if (const float wheel = ImGui::GetIO().MouseWheel; wheel != 0.0F) delta += wheel > 0.0F ? 1 : -1;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && ImGui::IsMouseHoveringRect(Stage(kFill0, 340.0F), Stage(kFill1, 380.0F))) {
            const float fx = (ImGui::GetIO().MousePos.x - Stage(kFill0, 0.0F).x) / Px(kFill1 - kFill0);
            delta += 1 + static_cast<int>(std::lround(std::clamp(fx, 0.0F, 1.0F) * static_cast<float>(q.maximum - 1))) - q.value;
        }
        if (delta != 0) result.changed = q.Adjust(delta);
        const QuantityModal labels;
        const std::array<fo4::Hint, 2> hints{{{FUSIONUI_PAD_A, fo4::AcceptKeyName(), labels.accept}, {FUSIONUI_PAD_B, "TAB", labels.cancel}}};
        const int clicked = fo76::HintBar(hints, 580.0F, 285.0F, ink, 0.6F);
        if (nav.accept || clicked == 0) result.choice = 0;
        else if (nav.cancel || clicked == 1) result.choice = 1;
        return result;
    }

    PipBoyResult InventoryList(const PipBoyView& v, const Nav& nav) {
        auto& input = common::ContextSlot<TradeInput>();
        const bool wasEnabled = input.enabled;
        input.enabled = input.enabled && v.interactive;
        PipBoyResult result;
        const ImU32 tint = PipBoyTint(v.tint);
        const ImU32 ink = Tint(tint, 1.0F);
        auto* list = Canvas();

        // Page header: STAT / INV / DATA / RADIO 36 bold on a rule at 63 with end ticks; selector
        // brackets slide to the selected title.
        constexpr std::array<const char*, 4> kPages{"STAT", "INV", "DATA", "RADIO"};
        constexpr std::array<float, 4> kPageX{192.5F, 344.2F, 497.0F, 666.7F};
        const int page = std::clamp(v.page, 0, 3);
        const float pageW = TextWidth(36.0F, kPages[static_cast<std::size_t>(page)], true);
        const float bx = Slide(ImGui::GetID("##pip-page-x"), kPageX[static_cast<std::size_t>(page)]);
        const float bl = bx - pageW / 2 - 15.0F, br = bx + pageW / 2 + 15.0F;
        Rect(38.1F, 63.1F, bl, 65.1F, ink);
        Rect(br, 63.1F, 834.8F, 65.1F, ink);
        Rect(38.1F, 63.1F, 40.1F, 73.2F, ink);
        Rect(832.8F, 63.1F, 834.8F, 73.2F, ink);
        for (const float x : {bl, br - 2.0F}) Rect(x, 35.2F, x + 2.0F, 65.1F, ink);
        Rect(bl, 35.2F, bl + 9.0F, 37.2F, ink);
        Rect(br - 9.0F, 35.2F, br, 37.2F, ink);
        for (std::size_t i = 0; i < kPages.size(); ++i) Text(kPageX[i], 15.0F, 36.0F, kPages[i], ink, true, 0.0F, Align::Center);
        if (common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD) {
            common::PadGlyph(list, Stage(71.0F, 40.0F), Px(14.0F), FUSIONUI_PAD_LT, ink);
            common::PadGlyph(list, Stage(800.8F, 40.0F), Px(14.0F), FUSIONUI_PAD_RT, ink);
        }

        // Tab header: 34 regular, neighbours at 55 % and 28 %.
        const int count = static_cast<int>(v.tabs.size());
        result.tab = -1;
        if (count > 0) {
            if (ImGui::IsKeyPressed(ImGuiKey_Z, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadL1, false)) result.tab = (v.tab + count - 1) % count;
            if (ImGui::IsKeyPressed(ImGuiKey_C, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadR1, false)) result.tab = (v.tab + 1) % count;
            const float slide = Slide(ImGui::GetID("##pip-carousel"), static_cast<float>(v.tab));
            const float cx = kPageX[static_cast<std::size_t>(page)];
            // Neighbours sit 133.3 and 254.3 out; longer labels push them out so they never overlap.
            const auto width = [&](int i) { return TextWidth(34.0F, Upper(v.tabs[static_cast<std::size_t>(((i % count) + count) % count)])); };
            const auto offsets = [&](int dir) {
                const float w0 = width(v.tab), w1 = width(v.tab + dir), w2 = width(v.tab + 2 * dir);
                const float one = std::max(133.3F, (w0 + w1) / 2 + 24.0F);
                return std::array<float, 3>{0.0F, one, one + std::max(121.0F, (w1 + w2) / 2 + 24.0F)};
            };
            const auto left = offsets(-1), right = offsets(1);
            constexpr std::array<float, 3> kShade{1.0F, 0.55F, 0.28F};
            list->PushClipRect(Stage(38.0F, 68.0F), Stage(835.0F, 125.0F), true);
            for (int i = 0; i < count; ++i) {
                const int slot = inv::CarouselSlot(i, v.tab, count);
                if (slot == 3) continue;
                const float pos = static_cast<float>(slot) + (static_cast<float>(v.tab) - slide);
                const float a = std::abs(pos);
                if (a > 2.5F) continue;
                const int lo = std::min(static_cast<int>(a), 2), hi = std::min(lo + 1, 2);
                const float t = std::min(a - static_cast<float>(lo), 1.0F);
                const auto& kOffset = pos < 0 ? left : right;
                const float off = kOffset[static_cast<std::size_t>(lo)] + (kOffset[static_cast<std::size_t>(hi)] - kOffset[static_cast<std::size_t>(lo)]) * t;
                const float shade = kShade[static_cast<std::size_t>(lo)] + (kShade[static_cast<std::size_t>(hi)] - kShade[static_cast<std::size_t>(lo)]) * t;
                const float x = cx + (pos < 0 ? -off : off);
                const auto label = Upper(v.tabs[static_cast<std::size_t>(i)]);
                const float half = TextWidth(34.0F, label) / 2;
                Text(x, 72.4F, 34.0F, label, Tint(tint, shade), false, 0.0F, Align::Center);
                if (slot != 0 && Hovered(x - half, 70.0F, x + half, 119.0F) && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) result.tab = i;
            }
            list->PopClipRect();
        }

        // Component view: the component list (at 37.5) and the owners list at 508, 350 wide,
        // centred 28 pt names and no selection.
        auto& model = *v.list;
        if (v.componentView) {
            const ListBox box{kPipListX - 7.4F, kPipListX + 482.4F, kPipListY, kPipPitch, kPipRowH, kPipRows};
            result.list = ListInput(box, static_cast<int>(v.components.size()), model, true, nav);
            for (int i = model.First(); i < model.Last(); ++i)
                PipRow(v.components[static_cast<std::size_t>(i)], kPipListY + static_cast<float>(i - model.First()) * kPipPitch,
                       i == model.Selected(), tint, kPipListX - 5.0F);
            if (model.First() > 0) ScrollArrow(64.5F, 145.8F, true, ink);
            if (model.Last() < static_cast<int>(v.components.size())) ScrollArrow(63.5F, 567.2F, false, ink);
            const int owners = std::min<int>(static_cast<int>(v.owners.size()), kPipRows);
            for (int i = 0; i < owners; ++i)
                Text(683.0F, kPipListY + static_cast<float>(i) * kPipPitch + 3.0F, 28.0F, v.owners[static_cast<std::size_t>(i)], ink,
                     false, 0.0F, Align::Center);
            if (static_cast<int>(v.owners.size()) > owners) ScrollArrow(837.5F, 567.2F, false, ink);
        } else {
            // Item list: 9 rows, 45.4 apart, from (42.5, 163.8); scroll arrows when it overflows.
            const ListBox box{kPipListX - 2.4F, kPipListX + 487.4F, kPipListY, kPipPitch, kPipRowH, kPipRows};
            result.list = ListInput(box, static_cast<int>(v.items.size()), model, true, nav);
            for (int i = model.First(); i < model.Last(); ++i)
                PipRow(v.items[static_cast<std::size_t>(i)], kPipListY + static_cast<float>(i - model.First()) * kPipPitch, i == model.Selected(), tint);
            if (model.First() > 0) ScrollArrow(69.5F, 145.8F, true, ink);
            if (model.Last() < static_cast<int>(v.items.size())) ScrollArrow(68.5F, 567.2F, false, ink);

            const int selected = model.Selected();
            if (selected >= 0 && selected < static_cast<int>(v.items.size())) {
                if (v.doll) DrawPaperDoll(*v.doll, tint);
                PipCard(v.items[static_cast<std::size_t>(selected)], tint, v.doll != nullptr);
            }
        }

        // Bottom bar: three #333 boxes at 629.8; weight and caps 28 bold with
        // their icons, the DMG / DR widget at the right end.
        const ImU32 boxFill = Tint(tint, 0.2F);
        Rect(37.1F, 629.6F, 234.7F, 674.8F, boxFill);
        Rect(236.1F, 629.6F, 437.0F, 674.8F, boxFill);
        Rect(437.4F, 629.6F, 837.8F, 674.8F, boxFill);
        if (!v.weight.empty()) {
            Icon("item.weight", 65.1F, 652.0F, 30.0F, ink);
            Text(90.1F, 636.0F, 28.0F, v.weight, ink, true);
        }
        if (!v.currencyAmount.empty()) {
            Icon("currency.caps", 264.8F, 652.8F, 32.0F, ink);
            Text(287.6F, 636.0F, 28.0F, v.currencyAmount, ink, true);
        }
        if (!v.damage.empty()) {
            Icon(v.damageIcon, 815.0F, 652.5F, 30.0F, ink);
            Text(792.0F, 636.0F, 28.0F, v.damage, ink, true, 0.0F, Align::Right);
        }
        // The bar is centred under the list so a full hint set clears the card.
        if (v.interactive) result.hint = fo76::HintBar(v.hints, 580.0F, 285.0F, ink, 0.6F);
        else result.tab = result.hint = -1;
        input.enabled = wasEnabled;
        return result;
    }

    void WorkbenchItems(const fusionui::screens::WorkbenchList& list) {
        constexpr float kCellWidth = 44.0F;
        if (list.layout) WorkbenchScreen(*list.layout);
        const ImU32 ink = theme::Hud(theme::Ink);
        if (!list.title.empty() || !list.headings.empty() || list.search) {
            const float y = list.headingTop;
            // The bench screen puts this line in its header band.
            float left = list.layout ? 657.9F + TextWidth(24.0F, Upper(list.layout->header), true, -0.4F) + 14.0F : list.x + 19.7F;
            if (!list.title.empty()) {
                ShadowText(left, y, 18.0F, list.title, ink, true, 0.7F);
                left += TextWidth(18.0F, list.title, true, 0.7F) + 12.0F;
            }
            float right = list.x + list.width - 7.9F;
            for (std::size_t c = list.headings.size(); c-- > 0; right -= kCellWidth) {
                const auto label = Fit(list.headings[c], 18.0F, kCellWidth - 4.0F, true);
                ShadowText(right, y, label.size, label.text, ink, true, 0.7F, Align::Right);
            }
            if (list.search) SearchField(left, y - 10.0F, std::max(left + 90.0F, right - 6.0F), y + 20.0F, *list.search, list.searchHint, list.searchActive);
            if (list.columnDividers && !list.rows.empty())
                for (std::size_t c = 1; c <= list.headings.size(); ++c) {
                    const float x = list.x + list.width - 7.9F - static_cast<float>(c) * kCellWidth;
                    Rect(x, y, x + 1.0F, list.rows.back().top + list.rows.back().height, Tint(ink, 1.0F, 0.25F));
                }
        }
        if (list.layout && !list.rows.empty()) {
            const auto& first = list.rows.front();
            const float pitch = list.rows.size() > 1 ? list.rows[1].top - first.top : first.height;
            for (float top = first.top; pitch > 0 && top + first.height <= 930.1F - kCardPad / 2; top += pitch)
                Rect(list.x, top, list.x + list.width, top + first.height - 2.0F, theme::CardRow);
        }
        // The stock rows keep their height: the icon stops at the plate.
        for (const auto& row : list.rows) {
            const float icon = std::min(28.0F * list.iconScale, kTradeRowH - 2.0F);
            if (!row.subtitle.empty() && row.height >= kTradeRowH + 12.0F)
                TradeRow(list.x, row.top, row.item, row.selected, false, list.width, kCellWidth, row.height - 2.0F, icon, row.subtitle);
            else TradeRow(list.x, row.top + (row.height - kTradeRowH) / 2, row.item, row.selected, false, list.width, kCellWidth, kTradeRowH, icon);
        }
        if (!list.notice.empty())
            ShadowText(list.x + 19.7F, list.layout ? fusionui::screens::kWorkbenchCentreRows.y0 + 6.0F : list.headingTop + 30.0F, 24.0F, list.notice, ink,
                       false, -0.1F);
        for (const auto& card : list.perkCards) {
            const auto& r = card.requirementBox;
            const auto& n = card.nameBox;
            const auto& l = card.lockBox;
            const auto requirement = Fit(card.requirement, std::min(20.0F, r.y1 - r.y0), r.x1 - r.x0, true);
            ShadowText(r.x0, r.y0, requirement.size, requirement.text, ink, true, 0.0F);
            const auto name = Fit(card.name, std::min(20.0F, n.y1 - n.y0), n.x1 - n.x0, true);
            ShadowText((n.x0 + n.x1) / 2, n.y0, name.size, name.text, ink, true, 0.0F, Align::Center);
            if (card.locked) ShadowIcon("item.locked", (l.x0 + l.x1) / 2, (l.y0 + l.y1) / 2, std::min(l.x1 - l.x0, l.y1 - l.y0), ink);
        }
        if (!list.rows.empty()) {
            // A small gold triangle hanging off the panel's edge, outside it; without the bench screen the edges are the rows' own.
            const float mid = list.layout ? 961.5F : list.x + list.width / 2;
            const float top = list.layout ? 519.7F : list.rows.front().top - 2.0F;
            const float bottom = list.layout ? 930.1F : list.rows.back().top + list.rows.back().height + 2.0F;
            const auto arrow = [&](float edge, float apex) {
                Canvas()->AddTriangleFilled(Stage(mid - 8.0F, edge), Stage(mid + 8.0F, edge), Stage(mid, apex), theme::Hud(theme::Gold));
            };
            if (list.moreAbove) arrow(top, top - 8.0F);
            if (list.moreBelow) arrow(bottom, bottom + 8.0F);
        }
        ModEffectsBar(list.modEffects);
    }
}
