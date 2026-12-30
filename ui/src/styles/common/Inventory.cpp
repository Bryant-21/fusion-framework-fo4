#include "styles/ConditionLabel.h"
#include "styles/common/NumberedCondition.h"
#include "styles/ConditionFill.h"
#include "styles/common/Inventory.h"
#include "styles/common/InventoryParts.h"
#include "styles/Frames.h"
#include "styles/Controls.h"
#include "kit/Localization.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/screens/ConditionCards.h"
#include "core/IconRuns.h"
#include "core/InventoryStyles.h"

#include <format>
#include <array>
#include <cmath>

extern "C" __declspec(dllexport) void FUSIONUI_SetConditionNumbers(bool enabled, const char* alignment) {
    fusionui::styles::SetConditionNumbers(enabled, alignment);
}

namespace fusionui::styles::inventory {
    namespace {
        using namespace hudDraw;
        using modern::theme::Family;
        namespace rows = core::inventory::styles;
        namespace rules = core::inventory;

        using namespace parts;
        void EquipmentCondition(float x, float y, float width, float value, ImU32 ink, float threshold) {
            if (NumberedCondition(x, y, width, value, ink, threshold)) return;
            if (threshold <= 0 || value > 1) return Condition(x, y, width, value, ink);
            Box(x, y - 1, width, 6, Fade(ink, .15F));
            ConditionFill(kit::Canvas(), At(x, y - 1), At(x + width, y + 5), value, threshold, ink, Fade(ink, .35F));
        }

        float Width() { return kit::CurrentStage().w / Scale(); }
        ImU32 Ink(ImU32 tint = 0) { return tint ? tint : fo76::theme::MenuInk(); }

        using namespace controls;

        // FNV capitalises its tab strip and panel headers whatever the source string says.
        std::string FnvCaps(std::string_view text) { return FamilyNow() == Family::NewVegas ? rules::Upper(text) : std::string(text); }

        float Scroll(const char* name, Rect box, float content, ImU32 ink, bool interactive, bool keys = false) {
            auto* storage = ImGui::GetStateStorage();
            const auto id = ImGui::GetID(name);
            float offset = storage->GetFloat(id);
            if (interactive) {
                if (Hover(box)) offset -= ImGui::GetIO().MouseWheel * 28;
                if (keys) {
                    if (ImGui::IsKeyPressed(ImGuiKey_PageDown) || ImGui::IsKeyPressed(ImGuiKey_GamepadRStickDown)) offset += 56;
                    if (ImGui::IsKeyPressed(ImGuiKey_PageUp) || ImGui::IsKeyPressed(ImGuiKey_GamepadRStickUp)) offset -= 56;
                }
            }
            offset = std::clamp(offset, 0.0F, std::max(0.0F, content - box.height));
            storage->SetFloat(id, offset);
            if (content > box.height) {
                const float thumb = box.height * box.height / content;
                Box(box.x + box.width - 3, box.y + (box.height - thumb) * offset / (content - box.height), 2, thumb, ink);
            }
            return offset;
        }

        std::string Ellipsized(const std::string& text, float size, float width, bool bold, const std::string& suffix = {}) {
            if (TextWidth(size, text + suffix, bold) <= width) return text + suffix;
            std::size_t low = 0, high = rules::Utf8Length(text);
            while (low < high) {
                const auto middle = (low + high + 1) / 2;
                if (TextWidth(size, text.substr(0, rules::Utf8Prefix(text, middle)) + "…" + suffix, bold) <= width) low = middle;
                else high = middle - 1;
            }
            return text.substr(0, rules::Utf8Prefix(text, low)) + "…" + suffix;
        }

        std::string RowName(const view::Item& item, float size, float width, bool bold) {
            return Ellipsized(item.name, size, width, bold, item.count == 1 ? std::string{} : std::format(" ({})", item.count));
        }

        float SearchField(float x, float y, float width, const std::string& text, const std::string& hint, bool active, ImU32 ink) {
            constexpr float kHeight = 16, kSize = 12;
            kit::Canvas()->AddRect(At(x, y), At(x + width, y + kHeight), Fade(ink, active ? 1.0F : 0.6F), 0, 0, Px(1));
            auto shown = text.empty() ? hint : text;
            while (!shown.empty() && TextWidth(kSize, shown, false) > width - 10) shown.erase(0, rules::Utf8Prefix(shown, 1));
            Text(x + 4, y + (kHeight - kSize) / 2 - 1, kSize, shown, Fade(ink, text.empty() ? 0.5F : 1.0F), Align::Left, false);
            if (active && std::fmod(ImGui::GetTime(), 1.0) < 0.5) {
                const float caret = x + 5 + (text.empty() ? 0 : TextWidth(kSize, shown, false));
                Line(caret, y + 3, caret, y + kHeight - 3, ink);
            }
            return x + width;
        }

        float CardWidth(float center) {
            const float nominal = FamilyNow() == Family::Skyrim ? 410.0F : Classic() ? 350.0F : 340.0F;
            return std::min(nominal, std::max(80.0F, 2 * std::min(center, Width() - center) - 16));
        }

        bool HasStat(const view::StatRow& stat) {
            return !stat.label.empty() || !stat.value.empty() || !stat.labelIcon.empty() || !stat.valueIcon.empty() || stat.compare != 0;
        }

        enum class CardMode { Details, Stats, Interactive, Trade, Bench };
        // FO4's bench list rows; the card beside it keeps their lines, its last one 12 (the card's margin) over `bottom`.
        constexpr float kBenchPitch = 28;
        float DrawCard(const view::Item& item, float center, float bottom, ImU32 ink, float maximum = 450, bool interactive = true, float widthLimit = FLT_MAX, CardMode mode = CardMode::Details, float threshold = 0) {
            if (item.disabled) ink = Fade(ink, 0.5F);
            const float width = std::min(CardWidth(center), widthLimit), left = center - width / 2, inner = width - 24;
            const std::string title = mode == CardMode::Stats ? localization::Text("ITEM STATS") : item.name + (item.count == 1 ? "" : std::format(" ({})", item.count));
            const rules::RowFlags flags{item.equipped, item.favorite, item.tagged, item.quest, item.setItem, item.setActive, item.locked};
            const std::string_view lead = item.locked ? "item.locked" : "";
            const auto trailing = rules::TrailingIcons(flags);
            const bool badges = item.legendaryStars > 0 || item.unique || !lead.empty() || !trailing.empty();
            const float pitch = mode == CardMode::Trade ? 20.0F : mode == CardMode::Bench ? kBenchPitch : 23.0F;
            const float iconRoom = item.iconRuns.empty() && item.iconKey.empty() ? 0.0F : 27.0F;
            float full = 24 + WrappedHeight(20, inner - iconRoom, title, true) + WrappedHeight(12, inner, item.typeLine) + WrappedHeight(14, inner, item.description);
            if (badges) full += 22;
            if (item.condition >= 0) full += pitch;
            for (const auto& stat : item.stats) if (HasStat(stat)) full += pitch;
            if (item.weight >= 0) full += pitch;
            if (item.value >= 0) full += pitch;
            const float height = std::min(full, std::min(maximum, std::max(70.0F, bottom - 90)));
            const float top = bottom - height;
            struct Scroll { ImGuiID item{}; float offset{}; };
            auto& scroll = common::ContextSlot<Scroll>();
            const auto id = ImGui::GetID(item.name.c_str());
            if (id != scroll.item) { scroll.item = id; scroll.offset = 0; }
            if (interactive && Hover({left, top, width, height})) scroll.offset -= ImGui::GetIO().MouseWheel * 28;
            if (interactive && !ImGui::GetIO().WantTextInput && (mode == CardMode::Interactive || mode == CardMode::Trade)) {
                if (ImGui::IsKeyPressed(ImGuiKey_Home)) scroll.offset = 0;
                if (ImGui::IsKeyPressed(ImGuiKey_End)) scroll.offset = full;
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadRStickDown)) scroll.offset += 28;
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadRStickUp)) scroll.offset -= 28;
            }
            scroll.offset = std::clamp(scroll.offset, 0.0F, std::max(0.0F, full - height));
            frames::Panel(left, top, width, height, ink, mode != CardMode::Interactive);
            kit::Canvas()->PushClipRect(At(left + 6, top + 5), At(left + width - 6, bottom - 5), true);
            float y = top + 12 - scroll.offset;
            ItemIcon(item.iconRuns, item.iconKey, left + width - 18, y + 10, 20, IconInk(item.iconTint, ink));
            y = Wrapped(left + 12, y, 20, inner - iconRoom, title, ink, true, Align::Left);
            if (badges) {
                float x = left + 20;
                if (!lead.empty()) { Icon(lead, x, y + 8, 14, ink); x += 20; }
                for (const auto key : trailing) { Icon(key, x, y + 8, 14, ink); x += 20; }
                Stars(item.legendaryStars, x, y + 8, 14, ink);
                if (item.unique) Icon("item.unique", x + std::max(0, item.legendaryStars) * 16.0F, y + 8, 15, ink);
                y += 22;
            }
            y = Wrapped(left + 12, y, 12, inner, item.typeLine, Fade(ink, 0.7F), false, Align::Left);
            y = Wrapped(left + 12, y, 14, inner, item.description, ink, false, Align::Left);
            // As the list's rows place their text.
            if (mode == CardMode::Bench) y += (kBenchPitch - 14) / 2 - 1.4F;
            if (item.condition >= 0) {
                Text(left + 12, y, 14, fusionui::styles::ConditionLabel(), ink, Align::Left, false);
                EquipmentCondition(left + 75, y + 8, inner - 63, item.condition, ink, threshold);
                y += pitch;
            }
            for (const auto& stat : item.stats) if (HasStat(stat)) { Stat(stat, left + 12, y, inner, ink); y += pitch; }
            if (item.weight >= 0) { Stat({localization::Text("Weight"), rules::FormatNumber(item.weight), {}, {}, 0, item.weightDelta}, left + 12, y, inner, ink); y += pitch; }
            if (item.value >= 0) Stat({localization::Text("Value"), std::to_string(item.value), {}, item.currency, 0, item.valueDelta}, left + 12, y, inner, ink);
            kit::Canvas()->PopClipRect();
            if (full > height) {
                const float thumb = (height - 16) * height / full;
                Box(left + width - 4, top + 8 + (height - 16 - thumb) * scroll.offset / (full - height), 2, thumb, ink);
            }
            return top;
        }

        float Lead(const view::Effect& effect) { return static_cast<float>(std::max(0, effect.stars) * 16 + (effect.icon.empty() ? 0 : 16)); }

        float EffectsHeight(std::span<const view::Effect> effects, float width) {
            float height = 0;
            for (const auto& effect : effects) height += WrappedHeight(14, width - Lead(effect), effect.text) + 4;
            return height;
        }

        void Effects(std::span<const view::Effect> effects, float center, float bottom, ImU32 ink, float widthLimit = FLT_MAX, float maximum = FLT_MAX, bool interactive = true) {
            const float width = std::min(CardWidth(center), widthLimit), x = center - width / 2;
            const float full = EffectsHeight(effects, width), height = std::min(full, maximum);
            const Rect box{x, bottom - height, width, height};
            float y = box.y - Scroll("##inventory-effects", box, full, ink, interactive);
            kit::Canvas()->PushClipRect(At(x, box.y), At(x + width, bottom), true);
            for (const auto& effect : effects) {
                const int stars = std::max(0, effect.stars);
                const ImU32 lineInk = effect.inactive ? (ink & ~IM_COL32_A_MASK) | ((ink >> IM_COL32_A_SHIFT) / 2 << IM_COL32_A_SHIFT) : ink;
                Stars(stars, x + 7, y + 8, 12, lineInk);
                if (!effect.icon.empty()) Icon(effect.icon, x + stars * 16 + 7, y + 8, 12, lineInk);
                y = Wrapped(x + Lead(effect), y, 14, width - Lead(effect), effect.text, lineInk, false, Align::Left) + 4;
            }
            kit::Canvas()->PopClipRect();
        }

        struct TradeLayout { bool open{}, wide{}, priceHeading{}; };
        bool Wide() { return common::ContextSlot<TradeLayout>().wide; }
        bool ClassicTrade() { return Classic() && common::ContextSlot<TradeLayout>().open; }
        struct TradeScope {
            explicit TradeScope(bool wide, bool priceHeading = false) { common::ContextSlot<TradeLayout>() = {true, wide, priceHeading}; }
            ~TradeScope() { common::ContextSlot<TradeLayout>() = {}; }
        };

        float TradeCardWidth(float center) {
            if (FamilyNow() == Family::Fallout4) return 250;
            if (Classic()) return 300;
            return Wide() ? 320.0F : CardWidth(center);
        }

        struct PanelPlace { Rect frame, list; float title; };
        PanelPlace Place(view::Side side) {
            const bool player = side == view::Side::Player;
            if (FamilyNow() == Family::Fallout4) {
                if (Wide()) {
                    const float width = (Width() - TradeCardWidth(Width() / 2)) / 2 - 40, x = player ? 22.0F : Width() - 22 - width;
                    return {{x, 195.5F, width, 326}, {x, player ? 223.0F : 223.5F, width, player ? 26.1F * 9 : 26.2F * 10}, 171};
                }
                const float x = player ? 185.35F : Width() - 505.85F;
                return {{x, 195.5F, 321.15F, 326}, {x, player ? 223.0F : 223.5F, 321.15F, player ? 26.1F * 9 : 26.2F * 10}, 171};
            }
            if (Classic()) {
                if (ClassicTrade()) {
                    const float width = Wide() ? 393.0F : 365.0F, inner = (Width() + TradeCardWidth(Width() / 2)) / 2 + 22;
                    const float x = player ? Width() - inner - width : inner;
                    return {{x - 8, 124, width + 16, 500}, {x, 134, width, 480}, 97};
                }
                const float x = player ? 50.0F : Width() - 443;
                return {{x - 8, 145, 409, 430}, {x, 160, 393, 400}, 115};
            }
            if (FamilyNow() == Family::Skyrim) return {{230, 100, 250, 500}, {235, 128, 240, 455}, 76};
            return {{52.0F / 1.5F, 128.0F / 1.5F, 426.5F / 1.5F, 500},
                    {52.0F / 1.5F, 128.0F / 1.5F, 426.5F / 1.5F, 500}, 95.0F / 1.5F};
        }

        constexpr float kCurrencyIcon = 13, kCurrencyGap = 4;

        // `y` is the name's top. `priceWidth`: the list's widest price, 0 without prices. `badges`: Starfield's wrapped name over a badge line, which needs its own tall rows.
        void ItemRow(Rect target, const view::Item& item, bool selected, ImU32 ink, float priceWidth, rows::Metrics metrics, float y,
                     std::string_view subtitle = {}, float cellWidth = 52, bool badges = true, float iconScale = 1, bool dividers = false) {
            auto color = selected && FamilyNow() != Family::Skyrim ? frames::OnHighlight(ink) : ink;
            if (item.disabled) color = Fade(color, 0.35F);
            float x = target.x + 12, right = target.x + target.width - 10;
            const float cy = target.y + target.height / 2;
            const rules::RowFlags flags{item.equipped, item.favorite, item.tagged, item.quest, item.setItem, item.setActive, item.locked};
            // In the margin, so marked and unmarked rows line up.
            const bool square = Classic() && !item.locked;
            if (const auto lead = rules::LeadIcon(flags); !lead.empty()) Icon(lead, target.x + 5, cy, square ? 7.0F : 10.0F, color);
            const bool icon = !item.iconRuns.empty() || !item.iconKey.empty();
            if (icon) {
                const float size = std::min((metrics.font + 2) * iconScale, target.height - 4);
                ItemIcon(item.iconRuns, item.iconKey, x + size / 2, cy, size, selected ? color : IconInk(item.iconTint, color));
                if (item.radBadge) {
                    const float mark = RadMarkSize(size);
                    RadMark(x + size - mark / 2, cy + size / 2 - mark / 2, mark, item.radBadge);
                }
                x += size + 6;
            }
            const float trailingMark = item.radBadge && !icon ? 14.0F : 0.0F;
            if (priceWidth > 0 && item.value >= 0) {
                const auto price = std::to_string(item.value);
                Text(right, y, metrics.font - 2, price, color, Align::Right, false);
                Icon(item.currency, right - TextWidth(metrics.font - 2, price, false) - kCurrencyGap - kCurrencyIcon / 2, cy, kCurrencyIcon, color);
                right -= priceWidth + kCurrencyGap + kCurrencyIcon + 8;
            }
            // shortcut: Tales' columns without their headings / search strip here (the fo76 style draws those);
            // add a heading row when another family needs sorting by click.
            const float cellY = subtitle.empty() ? y : target.y + (target.height - metrics.font) / 2;
            for (auto cell = item.cells.rbegin(); cell != item.cells.rend(); ++cell) {
                Text(right, cellY, metrics.font - 2, *cell, color, Align::Right, false, cellWidth - 4);
                right -= cellWidth;
                if (dividers) Line(right + 1, target.y, right + 1, target.y + target.height, Fade(color, 0.3F));
            }
            const float keySize = std::round(metrics.font * 0.7F);
            if (badges && FamilyNow() == Family::Starfield) {
                const float available = std::max(15.0F, right - x - 4), badgeY = target.y + target.height - 9;
                kit::Canvas()->PushClipRect(At(x, target.y + 4), At(x + available, target.y + target.height - 17), true);
                Wrapped(x, target.y + 4, metrics.font, available, item.name, color, true, Align::Left);
                kit::Canvas()->PopClipRect();
                float badgeX = x + 6;
                for (const auto key : rules::TrailingIcons(flags)) {
                    Icon(key, badgeX, badgeY, 12, color);
                    badgeX += 18;
                    if (key == "item.favorite" && !item.favoriteKey.empty()) {
                        Text(badgeX - 9, badgeY - 7, 11, item.favoriteKey, color, Align::Left, false);
                        badgeX += TextWidth(11, item.favoriteKey) + 2;
                    }
                }
                Stars(std::max(0, item.legendaryStars), badgeX, badgeY, 11, color);
                badgeX += std::max(0, item.legendaryStars) * 13.0F;
                if (item.unique) { Icon("item.unique", badgeX + 2, badgeY, 12, color); badgeX += 16; }
                if (trailingMark > 0) { RadMark(badgeX + 4, badgeY, 11, item.radBadge); badgeX += trailingMark; }
                if (item.count != 1) Text(badgeX + 8, badgeY - 7, 11, std::format("({})", item.count), color, Align::Left, false, std::max(15.0F, right - badgeX - 8));
                if (item.rowMeter >= 0) {
                    frames::Bar(target.x + 10, target.y + target.height - 1, target.width - 20, 1, std::min(item.rowMeter, 1.0F), Fade(color, item.rowMeter > 1 ? 0.35F : 1.0F));
                    if (item.rowMeter > 1) frames::Bar(target.x + 10, target.y + target.height - 1, target.width - 20, 1, item.rowMeter - 1, color);
                }
                return;
            }
            for (const auto key : rules::TrailingIcons(flags)) {
                if (key == "item.favorite" && !item.favoriteKey.empty()) {
                    Text(right, TextTop(target.y, target.height, keySize, false), keySize, item.favoriteKey, color, Align::Right, false);
                    right -= TextWidth(keySize, item.favoriteKey) + 1;
                }
                Icon(key, right - 6, cy, 13, color);
                right -= 18;
            }
            const int stars = std::max(0, item.legendaryStars);
            const float starWidth = stars * 13.0F + (item.unique ? 16.0F : 0.0F) + trailingMark;
            const std::string name = item.name + (item.count == 1 ? "" : std::format(" ({})", item.count));
            const float available = std::max(15.0F, right - x - starWidth - 4);
            kit::Canvas()->PushClipRect(At(x, target.y), At(x + available, target.y + target.height), true);
            // FO4 only turns the highlighted row's text black; the other families bold it.
            const bool bold = selected && FamilyNow() != Family::Fallout4;
            Text(x, y, metrics.font, RowName(item, metrics.font, available, bold), color, Align::Left, bold);
            kit::Canvas()->PopClipRect();
            const float starsX = x + std::min(TextWidth(metrics.font, name, bold), available) + 10;
            Stars(stars, starsX, cy, 11, color);
            if (item.unique) Icon("item.unique", starsX + stars * 13.0F + (stars ? 2 : 0), cy, 12, color);
            if (trailingMark > 0) RadMark(starsX + stars * 13.0F + (item.unique ? 16.0F : 0.0F) + 5, cy, 11, item.radBadge);
            if (!subtitle.empty()) {
                const float size = std::round(metrics.font * 0.62F);
                kit::Canvas()->PushClipRect(At(x, target.y), At(right, target.y + target.height), true);
                Text(x + 2, y + metrics.font, size, Ellipsized(std::string(subtitle), size, right - x - 4, false), Fade(color, 0.85F), Align::Left, false);
                kit::Canvas()->PopClipRect();
            }
            if (item.rowMeter >= 0) Condition(target.x + 10, target.y + target.height - 5, target.width - 20, item.rowMeter, color);
        }

        // The strip above the rows: the search field, the column pager and the headings over the rows' cells.
        constexpr float kHeaderHeight = 20;
        void ListHeader(view::Side side, const view::Panel& panel, Rect box, float cellsRight, float cellWidth, bool interactive, ImU32 ink,
                        view::ListResult& result) {
            const float y = box.y - kHeaderHeight - 2;
            float right = cellsRight;
            const auto heading = [&](int index, const std::string& label, float edge, float width) {
                const Rect target{edge - width + 2, y, width, kHeaderHeight};
                const bool sorted = index == panel.sortedHeading, lit = sorted || (interactive && Hover(target));
                const auto color = Fade(ink, lit ? 1.0F : 0.7F);
                const float fit = width - (sorted ? 12.0F : 4.0F);
                Text(edge, TextTop(y, kHeaderHeight, 12, sorted), 12, label, color, Align::Right, sorted, fit);
                if (sorted) {
                    const float x = edge - std::min(fit, TextWidth(12, label, true)) - 6, cy = y + kHeaderHeight / 2, h = panel.descending ? 2.5F : -2.5F;
                    kit::Canvas()->AddTriangleFilled(At(x - 3.5F, cy - h), At(x + 3.5F, cy - h), At(x, cy + h), color);
                }
                if (interactive && Click(target)) result.heading = index;
            };
            const float priceRight = box.x + box.width - 10;
            if (common::ContextSlot<TradeLayout>().priceHeading && !panel.headings.empty() && cellsRight < priceRight)
                heading(view::kPriceHeading, localization::Text("Value"), priceRight, priceRight - cellsRight);
            for (std::size_t c = panel.headings.size(); c-- > 0; right -= cellWidth) {
                heading(static_cast<int>(c), panel.headings[c], right, cellWidth);
                if (panel.columnDividers) Line(right - cellWidth + 1, y, right - cellWidth + 1, box.y, Fade(ink, 0.3F));
            }
            right -= 8;
            if (!panel.pager.empty()) {
                const float width = TextWidth(12, panel.pager, false);
                const Rect target{right - width, y, width, kHeaderHeight};
                Text(right, TextTop(y, kHeaderHeight, 12, false), 12, panel.pager, Fade(ink, interactive && Hover(target) ? 1.0F : 0.7F), Align::Right, false);
                if (interactive && Click(target)) result.pager = true;
                right -= width + 8;
            }
            if (!panel.search) return;
            const float x = box.x + 8, width = std::clamp(right - x, 50.0F, 180.0F);
            const auto min = At(x, y + 1), max = At(x + width, y + kHeaderHeight - 1);
            kit::Canvas()->AddRectFilled(min, max, IM_COL32(0, 0, 0, 120));
            kit::Canvas()->AddRect(min, max, Fade(ink, 0.6F), 0, 0, Px(1));
            SearchInput(side, panel, min, max, Font(false), Px(12 * core::styles::FontEm(FamilyNow(), false)), Px(4), ink, Fade(ink, 0.5F), interactive);
        }

        // `panel`: a trade list's; null for the Pip-Boy's.
        view::ListResult List(Rect box, std::span<const view::Item> items, view::ListModel& model, const view::Nav& nav,
                              bool focused, bool interactive, bool prices, ImU32 ink, view::Side side = view::Side::Player,
                              const view::Panel* panel = nullptr) {
            const bool player = side == view::Side::Player, typing = ImGui::GetIO().WantTextInput;
            const float iconScale = panel ? panel->iconScale : 1.0F;
            const bool dividers = panel && panel->columnDividers;
            const float cellWidth = ClassicTrade() ? 32.0F : Wide() ? 44.0F : 52.0F;
            auto metrics = rows::Rows(FamilyNow());
            if (FamilyNow() == Family::Fallout4 && player) metrics.pitch = metrics.selected = 26.1F;
            // The Classic fonts are so wide that names beside the number columns are cut at the full size.
            if (ClassicTrade()) metrics = {22, 22, Wide() ? 14.0F : 15.0F};
            const auto stock = metrics;
            const float room = (metrics.font + 2) * iconScale + 4;
            metrics.pitch = std::max(metrics.pitch, room);
            metrics.selected = std::max(metrics.selected, room);
            int dearest = 0;
            for (const auto& item : items) dearest = std::max(dearest, item.value);
            const float priceWidth = prices ? TextWidth(metrics.font - 2, std::to_string(dearest), false) : 0;
            model.SetVisibleRows(rows::VisibleRows(metrics, box.height));
            model.SetCount(static_cast<int>(items.size()));
            const int before = model.Selected();
            view::ListResult result;
            if (panel && HasHeader(*panel)) {
                const float cellsRight = box.x + box.width - 10 - (priceWidth > 0 ? priceWidth + kCurrencyGap + kCurrencyIcon + 8 : 0);
                ListHeader(side, *panel, box, cellsRight, cellWidth, interactive, ink, result);
            }
            if (focused && interactive && !typing) {
                if (nav.dy) model.Move(nav.dy, false);
                if (nav.accept) result.activated = model.Selected();
                if (ImGui::IsKeyPressed(ImGuiKey_PageDown)) model.Page(1);
                if (ImGui::IsKeyPressed(ImGuiKey_PageUp)) model.Page(-1);
            }
            const bool scrolled = interactive && Hover(box) && model.Wheel(ImGui::GetIO().MouseWheel);
            if (interactive) {
                for (const auto& row : rows::RowBoxes(metrics, model.First(), model.Count(), model.Selected(), box.y, box.height)) {
                    const Rect target{box.x, row.top, box.width, row.height};
                    const auto delta = ImGui::GetIO().MouseDelta;
                    if (Hover(target) && (scrolled || delta.x != 0 || delta.y != 0)) model.Select(row.index);
                    if (Click(target)) { model.Select(row.index); result.activated = row.index; }
                }
            }
            result.selectionChanged = before != model.Selected();
            kit::Canvas()->PushClipRect(At(box.x - 25, box.y), At(box.x + box.width + 25, box.y + box.height), true);
            for (const auto& row : rows::RowBoxes(metrics, model.First(), model.Count(), model.Selected(), box.y, box.height)) {
                const auto& item = items[static_cast<std::size_t>(row.index)];
                const bool selected = row.index == model.Selected();
                const Rect target{box.x, row.top, box.width, row.height};
                Selection(target, selected, focused, ink, player);
                const float grown = row.height - (selected ? stock.selected : stock.pitch);
                const float y = FamilyNow() == Family::Skyrim ? row.top + (selected ? 20.65F : 5.65F) + std::max(0.0F, grown) / 2
                                                                : TextTop(row.top, row.height, metrics.font, selected && FamilyNow() != Family::Fallout4);
                ItemRow(target, item, selected, ink, priceWidth, metrics, y, {}, cellWidth, true, iconScale, dividers);
            }
            kit::Canvas()->PopClipRect();
            if (model.Count() > model.VisibleRows()) {
                const float thumb = box.height * static_cast<float>(model.VisibleRows()) / model.Count();
                const float top = box.y + (box.height - thumb) * model.First() / std::max(1, model.Count() - model.VisibleRows());
                Box(box.x + box.width + 5, top, 2, thumb, Fade(ink, 0.6F));
            }
            return result;
        }

        view::ListResult DrawPanel(view::Side side, const view::Panel& panel, std::span<const view::Item> items,
                                   view::ListModel& model, bool focused, const view::Nav& nav, bool prices, bool interactive,
                                   const Rect* beside = nullptr) {
            auto place = Place(side);
            if (Classic() && HasHeader(panel)) place.list.y += kHeaderHeight, place.list.height -= kHeaderHeight;
            const auto ink = focused || beside ? Ink() : Fade(Ink(), 0.7F);
            // ContainerMenu turns the shaded background on for both list panels.
            if (beside) frames::Panel(beside->x - 5, beside->y - 28, beside->width + 10, beside->height + 45, ink, true);
            if (beside)
                return List(*beside, items, model, nav, focused, interactive, prices, ink, side, &panel);
            frames::Panel(place.frame.x, place.frame.y, place.frame.width, place.frame.height, ink, true);
            Text(place.list.x + 8, place.title, 22, FnvCaps(panel.title), ink, Align::Left, true, place.list.width - 16);
            auto result = List(place.list, items, model, nav, focused, interactive, prices, ink, side, &panel);
            const float footer = place.frame.y + place.frame.height + 11;
            Text(place.list.x, footer, 14, panel.weight, ink, Align::Left, false, place.list.width / 2);
            Text(place.list.x + place.list.width / 2, footer + 1, 12, panel.footnote, Fade(ink, 0.8F), Align::Center, false, place.list.width / 3);
            if (!panel.currencyAmount.empty()) {
                Icon(panel.currency, place.list.x + place.list.width - std::min(80.0F, TextWidth(14, panel.currencyAmount, false)) - 12, footer + 9, 16, ink);
                Text(place.list.x + place.list.width, footer, 14, panel.currencyAmount, ink, Align::Right, false, 80);
            }
            return result;
        }

        bool Enabled(std::span<const bool> enabled, int index) { return index >= 0 && (enabled.empty() || (index < static_cast<int>(enabled.size()) && enabled[static_cast<std::size_t>(index)])); }

        int Categories(std::span<const std::string> tabs, int selected, std::span<const bool> enabled, bool interactive, ImU32 tint = 0) {
            const bool starfield = FamilyNow() == Family::Starfield;
            const float x = starfield ? 52.0F / 1.5F : 35.0F, width = starfield ? 426.5F / 1.5F : 150.0F;
            const float normal = starfield ? 83.0F / 1.5F : 40.0F, expanded = starfield ? normal : 80.0F;
            const int visible = rows::VisibleRows({normal, expanded, 20}, 540);
            const int first = std::max(0, selected - visible + 1);
            float y = starfield ? 128.0F / 1.5F : 60.0F;
            int clicked = -1;
            for (int i = first; i < static_cast<int>(tabs.size()) && i < first + visible; ++i) {
                const bool active = i == selected, available = Enabled(enabled, i);
                const float height = active ? expanded : normal;
                const auto ink = Fade(Ink(tint), available ? active ? 1.0F : 0.6F : 0.25F);
                if (starfield) Selection({x, y, width, height}, active, true, ink, true);
                const float font = starfield ? 20.0F / 1.5F : active ? 26.0F : 20.0F;
                Text(x + 6, y + (height - font) / 2, font, tabs[static_cast<std::size_t>(i)], ink,
                     Align::Left, active || starfield, width - 12, starfield ? 0 : 0.8F);
                if (interactive && available && Click({x, y, width, height})) clicked = i;
                y += height;
            }
            return clicked;
        }

        int Cycle(std::span<const std::string> tabs, int selected, std::span<const bool> enabled, bool interactive, const view::TabKeys& keys = {}) {
            if (!interactive || ImGui::GetIO().WantTextInput) return -1;
            const auto pressed = [](ImGuiKey key, std::uint32_t pad) {
                return (key != ImGuiKey_None && ImGui::IsKeyPressed(key)) || common::PadPressed(pad);
            };
            int direction = 0;
            if (pressed(keys.previousKey, keys.previousPad)) --direction;
            if (pressed(keys.nextKey, keys.nextPad)) ++direction;
            return rows::NextTab(selected, direction, static_cast<int>(tabs.size()), enabled);
        }

        int Tabs(std::span<const std::string> tabs, int selected, std::span<const bool> enabled, bool interactive, ImU32 tint = 0,
                 const view::TabKeys& keys = {}) {
            const int moved = Cycle(tabs, selected, enabled, interactive, keys);
            if (FamilyNow() == Family::Skyrim || FamilyNow() == Family::Starfield) {
                const int clicked = Categories(tabs, selected, enabled, interactive, tint);
                return clicked >= 0 ? clicked : moved;
            }
            const float width = (Width() - 100) / static_cast<float>(std::max<std::size_t>(1, tabs.size()));
            for (std::size_t i = 0; i < tabs.size(); ++i) {
                const float x = 50 + static_cast<float>(i) * width;
                const bool active = static_cast<int>(i) == selected, available = Enabled(enabled, static_cast<int>(i));
                const auto ink = Fade(Ink(tint), available ? active ? 1.0F : 0.6F : 0.25F);
                Text(x + width / 2, 62, active ? 20.0F : 17.0F, FnvCaps(tabs[i]), ink, Align::Center, active, width - 8);
                if (active) Line(x + 4, 91, x + width - 4, 91, ink, Classic() ? 2.0F : 1.0F);
                if (interactive && available && Click({x, 55, width, 39})) return static_cast<int>(i);
            }
            return moved;
        }

        struct Browser {
            Family family{Family::Fallout76};
            std::uint64_t session{};
            int tab{-1}, selected{};
            bool categories{true};
            double time{-1};
        };

        Browser& Browse(bool pipboy, int tab, std::uint64_t session = 0) {
            auto& state = common::ContextSlot<std::array<Browser, 2>>()[pipboy ? 1 : 0];
            if (state.family != FamilyNow() || state.session != session || ImGui::GetTime() < state.time)
                state = {.family = FamilyNow(), .session = session, .tab = tab, .selected = tab};
            if (state.tab != tab) { state.selected = tab; state.tab = tab; }
            state.time = ImGui::GetTime();
            return state;
        }

        struct CategoryResult { int tab{-1}, hint{-1}; bool consumed{true}; };
        CategoryResult CategoryPage(Browser& state, std::span<const std::string> tabs, std::span<const bool> enabled,
                                    std::span<const view::Hint> hints, const view::Nav& nav, bool interactive, bool returning, ImU32 tint = 0) {
            CategoryResult result;
            if (interactive && !returning) {
                const int moved = rows::NextTab(state.selected, nav.dy, static_cast<int>(tabs.size()), enabled);
                if (moved >= 0) state.selected = moved;
                if (const int cycled = Cycle(tabs, state.selected, enabled, true); cycled >= 0) state.selected = cycled;
            }
            const int clicked = Categories(tabs, state.selected, enabled, interactive && !returning, tint);
            int back = -1;
            for (std::size_t i = 0; i < hints.size(); ++i) if (hints[i].padButton == FUSIONUI_PAD_B) back = static_cast<int>(i);
            std::vector<view::Hint> actions{{FUSIONUI_PAD_A, fo4::AcceptKeyName(), "SELECT", !tabs.empty() && Enabled(enabled, state.selected)}};
            if (back >= 0) actions.push_back(hints[static_cast<std::size_t>(back)]);
            const int hint = ScreenHints(actions, Ink(tint), interactive && !returning);
            if (interactive && !returning && (clicked >= 0 || nav.accept || hint == 0)) {
                if (clicked >= 0) state.selected = clicked;
                if (!tabs.empty() && Enabled(enabled, state.selected)) { state.categories = false; result.tab = state.selected; }
            }
            if (interactive && !returning && (nav.cancel || hint == 1)) {
                result.hint = back;
                result.consumed = false;
            }
            return result;
        }

        std::optional<view::PreviewSlot> Preview(float center, float top, float bottom) {
            if (bottom - top < 65) return {};
            const float size = std::min(180.0F, bottom - top);
            const auto position = At(center, top + size / 2);
            const auto display = ImGui::GetIO().DisplaySize;
            return view::PreviewSlot{position.x / display.x, position.y / display.y, std::min(1.0F, Px(size) / display.y)};
        }

        float SingleCardCenter() { return Wide() ? Width() - 30 - TradeCardWidth(0) / 2 : Width() - 235; }

        // Skyrim's and Starfield's transfer list: between the category column and the item card, as wide as the screen
        // allows while leaving a gap to see the world through, so names keep their room beside the number columns.
        Rect TradeList() {
            const bool starfield = FamilyNow() == Family::Starfield;
            const float x = starfield ? (52.0F + 426.5F) / 1.5F + 12 : 35 + 150 + 15;
            const float center = SingleCardCenter(), card = center - TradeCardWidth(center) / 2;
            return {x, 128, std::max(240.0F, card - 180 - x), starfield ? 500.0F : 455.0F};
        }

        void OwnerHeader(const view::TradeView& model, int& column, bool interactive) {
            const float x = TradeList().x - 8;
            const float width = (Width() - x - 35) / 2;
            for (int side = 0; side < 2; ++side) {
                const auto& panel = side ? model.other : model.player;
                const Rect box{x + side * width, 16, width - 10, 64};
                const auto ink = Fade(Ink(), column == side ? 1.0F : 0.5F);
                if (column == side) Box(box.x, box.y, box.width, box.height, Fade(ink, 0.18F));
                Box(box.x, box.y + box.height - 3, box.width, column == side ? 3.0F : 1.0F, ink);
                Text(box.x + 8, box.y + 4, 20, panel.title, ink, Align::Left, true, box.width - 16);
                Text(box.x + 8, box.y + 37, 12, panel.weight, ink, Align::Left, false, box.width / 2);
                Text(box.x + box.width / 2, box.y + 37, 12, panel.footnote, Fade(ink, 0.8F), Align::Center, false, box.width / 3);
                if (!panel.currencyAmount.empty()) {
                    Icon(panel.currency, box.x + box.width - 8 - std::min(box.width / 2 - 28, TextWidth(12, panel.currencyAmount, false)) - 11, box.y + 46, 14, ink);
                    Text(box.x + box.width - 8, box.y + 37, 12, panel.currencyAmount, ink, Align::Right, false, box.width / 2 - 28);
                }
                if (interactive && Click(box)) column = side;
            }
        }

        void Doll(const view::PaperDoll& doll, float center, float top, ImU32 ink) {
            const auto base = Fade(ink, 0.22F);
            if (Classic()) {
                const auto draw = [&](std::string_view key, ImU32 color) {
                    icons::DrawRect(kit::Canvas(), key, At(center - 105, top), At(center + 105, top + 210), color);
                };
                draw("fnv.paperdoll", base);
                draw("fnv.paperdoll.face", ink);
                if (doll.base != view::PaperDoll::Base::Underwear) Icon(doll.base == view::PaperDoll::Base::VaultSuit ? "paperdoll.vaultsuit" : "item.type.apparel", center - 80, top + 180, 24, ink);
                if (doll.goggles) Icon("paperdoll.goggles", center - 80, top + 30, 24, ink);
                if (doll.gasMask) Icon("paperdoll.gasmask", center - 80, top + 60, 24, ink);
                for (const auto& [key, covered] : std::array<std::pair<const char*, bool>, 6>{{
                    {"fnv.paperdoll.head", doll.helmet}, {"fnv.paperdoll.torso", doll.torso},
                    {"fnv.paperdoll.left_arm", doll.leftArm}, {"fnv.paperdoll.right_arm", doll.rightArm},
                    {"fnv.paperdoll.left_leg", doll.leftLeg}, {"fnv.paperdoll.right_leg", doll.rightLeg}}})
                    if (covered) draw(key, ink);
            } else {
            kit::Canvas()->AddCircleFilled(At(center, top + 18), Px(16), Fade(ink, doll.helmet ? 0.8F : 0.22F));
            const auto part = [&](float x, float y, float w, float h, bool covered) { Box(x, y, w, h, covered ? ink : base); };
            part(center - 21, top + 39, 42, 69, doll.torso);
            part(center - 43, top + 42, 17, 78, doll.leftArm);
            part(center + 26, top + 42, 17, 78, doll.rightArm);
            part(center - 21, top + 113, 18, 84, doll.leftLeg);
            part(center + 3, top + 113, 18, 84, doll.rightLeg);
            if (doll.base != view::PaperDoll::Base::Underwear) Line(center - 18, top + 88, center + 18, top + 88, Fade(ink, 0.5F), 2);
            if (doll.base == view::PaperDoll::Base::VaultSuit) Line(center, top + 40, center, top + 105, Fade(ink, 0.5F), 3);
            if (doll.goggles) Line(center - 16, top + 14, center + 16, top + 14, ink, 3);
            if (doll.gasMask) { frames::Diamond(center, top + 25, 10, ink); Icon("resist.poison", center, top + 25, 12, ink); }
            }
            Icon(doll.resistIcon, center + 80, top + 14, 20, ink);
            if (Classic()) {
                Text(center + 45, top + 1, 14, std::to_string(doll.head), ink);
                Text(center + 40, top + 110, 14, std::to_string(doll.chest), ink);
                Text(center + 100, top + 70, 14, std::to_string(doll.leftArmResist), ink);
                Text(center - 100, top + 70, 14, std::to_string(doll.rightArmResist), ink, Align::Right);
                Text(center + 65, top + 185, 14, std::to_string(doll.leftLegResist), ink);
                Text(center - 65, top + 185, 14, std::to_string(doll.rightLegResist), ink, Align::Right);
                return;
            }
            Text(center + 38, top + 1, 14, std::to_string(doll.head), ink);
            Text(center + 52, top + 68, 14, std::to_string(doll.chest), ink);
            Text(center - 63, top + 88, 14, std::to_string(doll.leftArmResist), ink, Align::Right);
            Text(center + 63, top + 105, 14, std::to_string(doll.rightArmResist), ink);
            Text(center - 37, top + 173, 14, std::to_string(doll.leftLegResist), ink, Align::Right);
            Text(center + 37, top + 190, 14, std::to_string(doll.rightLegResist), ink);
        }

        void PipFooter(const view::PipBoyView& model, ImU32 ink) {
            Text(40, 634, 14, model.weight, ink, Align::Left, false, 180);
            Icon("currency.caps", Width() / 2 - 65, 645, 17, ink);
            Text(Width() / 2, 635, 14, model.currencyAmount, ink, Align::Left, false, 100);
            if (!model.damage.empty()) {
                Icon(model.damageIcon, Width() - 115, 645, 18, ink);
                Text(Width() - 90, 635, 14, model.damage, ink, Align::Left, false, 70);
            }
        }

        Rect Modal(float width, float height, std::string_view title, ImU32 tint = 0) {
            height = std::min(height, 630.0F);
            Box(0, 0, Width(), 720, IM_COL32(0, 0, 0, 150));
            const Rect box{(Width() - width) / 2, (720 - height) / 2, width, height};
            frames::TitledPanel(box.x, box.y, box.width, box.height, title, Ink(tint), true);
            return box;
        }

        float ModalWidth() { return FamilyNow() == Family::Skyrim ? 410.0F : FamilyNow() == Family::Starfield ? 500.0F : Classic() ? 480.0F : 540.0F; }

        template <class Available>
        int MoveOption(int selected, int direction, int count, Available available) {
            if (!count) return -1;
            selected = std::clamp(selected, 0, count - 1);
            if (direction) {
                int next = selected;
                for (int i = 0; i < count; ++i) {
                    next = (next + (direction > 0 ? 1 : count - 1)) % count;
                    if (available(next)) return next;
                }
            }
            if (!available(selected)) for (int i = 0; i < count; ++i) if (available(i)) return i;
            return selected;
        }

        view::ModalResult QuantityDraw(const view::QuantityModal& modal, rules::Quantity& quantity, const view::Nav& nav, ImU32 tint, bool pipboy,
                                       const view::QuantityTotal& total) {
            view::ModalResult result;
            const int before = quantity.value;
            quantity.maximum = std::max(1, quantity.maximum);
            quantity.value = std::clamp(quantity.value, 1, quantity.maximum);
            const auto ink = Ink(tint);
            // The warning's line stays reserved, so the box doesn't jump while the slider crosses what the caps pay for.
            const auto box = Modal(ModalWidth(), total.value.empty() ? 195.0F : 248.0F, modal.header, ink);
            if (!total.value.empty()) {
                Icon(total.currency, Width() / 2 - 65, box.y + 182, 20, ink);
                Text(Width() / 2, box.y + 170, 22, total.value, ink, Align::Center);
                Wrapped(Width() / 2, box.y + 203, 15, box.width - 50, total.warning, ink, false, Align::Center);
            }
            Text(Width() / 2, box.y + 61, 40, std::to_string(quantity.value), ink, Align::Center);
            const Rect track{box.x + 44, box.y + 140, box.width - 88, 22};
            int delta = nav.dx;
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadR1) || ImGui::IsKeyPressed(ImGuiKey_PageUp)) delta += quantity.Step();
            if (ImGui::IsKeyPressed(ImGuiKey_GamepadL1) || ImGui::IsKeyPressed(ImGuiKey_PageDown)) delta -= quantity.Step();
            if (pipboy) {
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadR2)) delta += std::max(1, quantity.maximum / 4);
                if (ImGui::IsKeyPressed(ImGuiKey_GamepadL2)) delta -= std::max(1, quantity.maximum / 4);
            }
            if (Hover(box) && ImGui::GetIO().MouseWheel != 0) delta += ImGui::GetIO().MouseWheel > 0 ? 1 : -1;
            if (Click({track.x - 26, track.y, 22, 22})) --delta;
            if (Click({track.x + track.width + 4, track.y, 22, 22})) ++delta;
            quantity.Adjust(delta);
            struct Drag { bool active{}; int frame{-1}; };
            auto& drag = common::ContextSlot<Drag>();
            if (drag.frame + 1 != ImGui::GetFrameCount()) drag.active = false;
            drag.frame = ImGui::GetFrameCount();
            if (Click(track)) drag.active = true;
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) drag.active = false;
            if (drag.active) {
                const double fraction = std::clamp(static_cast<double>((ImGui::GetIO().MousePos.x - At(track.x, 0).x) / Px(track.width)), 0.0, 1.0);
                quantity.value = 1 + static_cast<int>(std::llround(fraction * (quantity.maximum - 1)));
            }
            frames::Bar(track.x, track.y + 9, track.width, 4, quantity.Fraction(), ink);
            Box(track.x + track.width * quantity.Fraction() - 2, track.y - 2, 4, 26, ink);
            Text(track.x - 16, track.y - 2, 23, "<", ink, Align::Center);
            Text(track.x + track.width + 16, track.y - 2, 23, ">", ink, Align::Center);
            const bool max = modal.maxValue > 0;
            std::array<view::Hint, 3> hints{{{FUSIONUI_PAD_A, fo4::AcceptKeyName(), modal.accept}, {FUSIONUI_PAD_LS, "Q", modal.max}, {FUSIONUI_PAD_B, "Tab", modal.cancel}}};
            if (!max) hints[1] = hints[2];
            const int clicked = ScreenHints(std::span(hints.data(), max ? 3U : 2U), ink);
            if (max && (clicked == 1 || ImGui::IsKeyPressed(ImGuiKey_Q, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadL3, false)))
                quantity.value = std::min(modal.maxValue, quantity.maximum);
            const int cancelAt = max ? 2 : 1;
            result.choice = nav.cancel || clicked == cancelAt ? 1 : nav.accept || clicked == 0 ? 0 : -1;
            result.changed = before != quantity.value;
            return result;
        }
    }

    void SearchInput(view::Side side, const view::Panel& panel, ImVec2 min, ImVec2 max, ImFont* font, float size, float inset, ImU32 ink, ImU32 hintInk,
                     bool enabled) {
        char buffer[97]{};
        panel.search->copy(buffer, sizeof(buffer) - 1);
        ImGui::PushID(side == view::Side::Player ? "trade-search-player" : "trade-search-other");
        ImGui::PushFont(font, size);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        ImGui::PushStyleColor(ImGuiCol_TextDisabled, hintInk);
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0F);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {inset, std::max(0.0F, (max.y - min.y - ImGui::GetFontSize()) / 2)});
        ImGui::SetCursorScreenPos(min);
        ImGui::SetNextItemWidth(max.x - min.x);
        if (panel.focusSearch && enabled) ImGui::SetKeyboardFocusHere();
        ImGui::BeginDisabled(!enabled);
        if (ImGui::InputTextWithHint("##search", panel.searchHint.c_str(), buffer, sizeof(buffer), ImGuiInputTextFlags_EscapeClearsAll))
            *panel.search = buffer;
        ImGui::EndDisabled();
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(3);
        ImGui::PopFont();
        ImGui::PopID();
    }

    void Balance(const view::TradeBalance& balance, float center, float top, ImU32 ink) {
        if (balance.label.empty()) return;
        constexpr float kHalf = 110, kHeight = 48, kPoint = 16;
        ink = Fade(ink, balance.dim ? 0.5F : 1.0F);
        const float left = center - kHalf, right = center + kHalf, line = top + 9, bottom = top + kHeight, middle = (line + bottom) / 2;
        Box(left, line, 2 * kHalf, bottom - line, IM_COL32(0, 0, 0, 150));
        const float label = std::min(TextWidth(14, balance.label, true), 2 * kHalf - 24);
        Line(left, line, center - label / 2 - 6, line, ink, 2);
        Line(center + label / 2 + 6, line, right, line, ink, 2);
        Line(left, bottom, right, bottom, ink, 2);
        for (const int side : {-1, 1}) {
            const float edge = center + side * kHalf;
            if (side == balance.arrow) kit::Canvas()->AddTriangleFilled(At(edge, line - 5), At(edge + side * kPoint, middle), At(edge, bottom + 5), ink);
            else Line(edge, line, edge, bottom, ink, 2);
        }
        Text(center, top, 14, balance.label, ink, Align::Center, true, 2 * kHalf - 24);
        if (balance.amount.empty()) return;
        const float icon = balance.currency.empty() ? 0.0F : 24.0F;
        const float start = center - (std::min(TextWidth(20, balance.amount, true), 2 * kHalf - 48) + icon) / 2;
        if (icon > 0) Icon(balance.currency, start + 9, middle + 4, 18, ink);
        Text(start + icon, middle - 8, 20, balance.amount, ink, Align::Left, true, 2 * kHalf - 48);
    }

    view::TradeResult TradeMenu(const view::TradeView& model, const view::Nav& nav, const view::Item* card, float threshold, bool priceHeading) {
        const TradeScope scope(WideLists(model), priceHeading);
        view::TradeResult result;
        result.column = std::clamp(model.column, 0, 1);
        if (model.interactive && nav.dx) result.column = nav.dx < 0 ? 0 : 1;
        const auto ink = Ink();
        const bool single = FamilyNow() == Family::Skyrim || FamilyNow() == Family::Starfield;
        if (single) Text(35, 22, 20, model.corner, Fade(ink, 0.65F), Align::Left, false, 150);
        else Text(Width() / 2, 12, 24, model.corner, Fade(ink, 0.65F), Align::Center, false, 300);
        if (single) OwnerHeader(model, result.column, model.interactive);
        const auto beside = TradeList();
        constexpr float kBalanceTop = 614;
        const float balanceCenter = single ? SingleCardCenter() : Width() / 2;
        if (FamilyNow() == Family::Starfield) {
            auto& state = Browse(false, model.tab, model.session);
            if (!model.interactive || (result.column == 0 ? model.player : model.other).focusSearch) state.categories = false;
            const bool returning = !state.categories && model.interactive && nav.cancel;
            if (returning) state.categories = true;
            if (state.categories) {
                const auto category = CategoryPage(state, model.tabs, model.tabEnabled, model.hints, nav, model.interactive, returning);
                // As Starfield's own inventory, the highlighted category's items show beside the categories.
                result.tab = category.tab >= 0 ? category.tab : state.selected;
                result.hint = category.hint;
                result.inputConsumed = category.consumed;
                const bool prices = model.kind == view::TradeKind::Barter;
                if (result.column == 0) DrawPanel(view::Side::Player, model.player, model.playerItems, *model.playerList, false, {}, prices, false, &beside);
                else DrawPanel(view::Side::Other, model.other, model.otherItems, *model.otherList, false, {}, prices, false, &beside);
                Balance(model.balance, balanceCenter, kBalanceTop, ink);
                return result;
            }
            result.tab = Cycle(model.tabs, model.tab, model.tabEnabled, model.interactive, model.tabKeys);
            if (const int clicked = Categories(model.tabs, model.tab, model.tabEnabled, model.interactive); clicked >= 0) result.tab = clicked;
        } else result.tab = Tabs(model.tabs, model.tab, model.tabEnabled, model.interactive, 0, model.tabKeys);
        const bool prices = model.kind == view::TradeKind::Barter;
        if (single) {
            if (result.column == 0) result.player = DrawPanel(view::Side::Player, model.player, model.playerItems, *model.playerList, true, nav, prices, model.interactive, &beside);
            else result.other = DrawPanel(view::Side::Other, model.other, model.otherItems, *model.otherList, true, nav, prices, model.interactive, &beside);
        } else {
            result.player = DrawPanel(view::Side::Player, model.player, model.playerItems, *model.playerList, result.column == 0, nav, prices, model.interactive);
            result.other = DrawPanel(view::Side::Other, model.other, model.otherItems, *model.otherList, result.column == 1, nav, prices, model.interactive);
            if (result.player.selectionChanged || result.player.activated >= 0) result.column = 0;
            if (result.other.selectionChanged || result.other.activated >= 0) result.column = 1;
        }
        const auto items = result.column == 0 ? model.playerItems : model.otherItems;
        const int selected = (result.column == 0 ? model.playerList : model.otherList)->Selected();
        if (selected >= 0 && selected < static_cast<int>(items.size())) {
            const auto& item = card ? *card : items[static_cast<std::size_t>(selected)];
            const float center = single ? SingleCardCenter() : Width() / 2;
            const float width = TradeCardWidth(center);
            const float kCardBottom = model.balance.label.empty() ? 638.0F : kBalanceTop - 12;
            const float modelTop = single ? 88.0F : 100.0F, modelBottom = single ? 205.0F : 250.0F;  // the card stops under the model
            const float effects = item.effects.empty() ? 0 : std::min(120.0F, EffectsHeight(item.effects, width)) + 9;
            const float top = DrawCard(item, center, kCardBottom, ink, kCardBottom - modelBottom - effects, model.interactive, width, CardMode::Trade, card ? threshold : 0.F);
            Effects(item.effects, center, top - 9, ink, width, 120, model.interactive);
            result.preview = Preview(center, modelTop, single ? std::clamp(top - effects, modelBottom, modelTop + 150) : modelBottom);
        }
        Text(Width() / 2, 644, 14, model.status, ink, Align::Center, false, Width() - 80);
        Balance(model.balance, balanceCenter, kBalanceTop, ink);
        if (model.interactive) result.hint = ScreenHints(model.hints, ink);
        return result;
    }

    int InspectCard(const view::Item& item, std::span<const view::Hint> hints, float threshold) {
        const auto ink = Ink();
        const int titleStars = std::max(0, item.legendaryStars);
        const float starWidth = item.name.empty() ? 0 : titleStars * 19.0F + (item.unique ? 24.0F : 0.0F);
        const float titleWidth = std::min(Width() - 80 - starWidth, TextWidth(28, item.name));
        const float titleX = (Width() - titleWidth - starWidth) / 2;
        Text(titleX, 23, 28, item.name, ink, Align::Left, true, titleWidth);
        if (!item.name.empty()) {
            Stars(titleStars, titleX + titleWidth + 12, 40, 17, ink);
            if (item.unique) Icon("item.unique", titleX + titleWidth + 12 + titleStars * 19.0F + (titleStars ? 2 : 0), 40, 18, ink);
        }
        if (item.iconKey == view::kInspectVaultBoy) {
            const auto* box = view::kInspectVaultBoyBox;
            frames::Panel(box[0], box[1], box[2], box[3], ink);
        }
        const bool about = item.mods.empty() && !item.description.empty();
        auto card = item;
        card.iconKey.clear();
        if (about) {
            card.description.clear();
            card.typeLine.clear();
        }
        const float center = std::min(190.0F, Width() / 4);
        const float top = DrawCard(card, center, 625, ink, 420, true, FLT_MAX, CardMode::Stats, threshold);
        Effects(item.effects, center, top - 12, ink);
        const float x = Width() - 365, width = 335;
        if (about) {
            const bool titled = !item.typeLine.empty();
            const float head = !titled ? 16.0F : frames::ClassicFrame() ? 34.0F : 60.0F;
            const float height = std::min(495.0F, head + WrappedHeight(16, width - 48, item.description) + 16);
            const float body = titled ? frames::TitledPanel(x, 130, width, height, item.typeLine, ink, true) + 8 : (frames::Panel(x, 130, width, height, ink, true), 130 + head);
            Wrapped(x + 24, body, 16, width - 48, item.description, ink, false, Align::Left);
        }
        if (item.mods.empty()) return ScreenHints(hints, ink);
        frames::Panel(x, 130, width, 495, ink, true);
        Text(x + width / 2, 142, 20, localization::Text("CURRENT MODS"), ink, Align::Center, true, width - 24);
        float full = 0;
        for (const auto& mod : item.mods) full += WrappedHeight(15, width - 30 - std::max(0, mod.stars) * 15, mod.text) + 10;
        auto* storage = ImGui::GetStateStorage();
        const auto id = ImGui::GetID("##inventory-mod-scroll");
        float offset = storage->GetFloat(id);
        if (Hover({x, 182, width, 430})) offset -= ImGui::GetIO().MouseWheel * 28;
        offset = std::clamp(offset, 0.0F, std::max(0.0F, full - 430));
        storage->SetFloat(id, offset);
        kit::Canvas()->PushClipRect(At(x + 10, 180), At(x + width - 10, 615), true);
        float y = 183 - offset;
        for (const auto& mod : item.mods) {
            const int stars = std::max(0, mod.stars);
            Stars(stars, x + 20, y + 8, 11, ink);
            y = Wrapped(x + 15 + stars * 15, y, 15, width - 30 - stars * 15, mod.text, ink, false, Align::Left) + 10;
        }
        kit::Canvas()->PopClipRect();
        return ScreenHints(hints, ink);
    }

    view::PipBoyResult InventoryList(const view::PipBoyView& model, const view::Nav& nav) {
        view::PipBoyResult result;
        const auto ink = Ink(model.tint);
        constexpr std::array<const char*, 4> pages{"STAT", "INV", "DATA", "RADIO"};
        Text(40, TextTop(0, 58, 24), 24, frames::Caption(pages[static_cast<std::size_t>(std::clamp(model.page, 0, 3))]), ink, Align::Left, true, 400);
        PipFooter(model, ink);
        if (FamilyNow() == Family::Starfield) {
            auto& state = Browse(true, model.tab);
            if (!model.interactive) state.categories = false;
            const bool returning = !state.categories && model.interactive && nav.cancel;
            if (returning) state.categories = true;
            if (state.categories) {
                const auto category = CategoryPage(state, model.tabs, {}, model.hints, nav, model.interactive, returning, model.tint);
                result.tab = category.tab;
                result.hint = category.hint;
                result.inputConsumed = category.consumed;
                return result;
            }
            result.tab = Cycle(model.tabs, model.tab, {}, model.interactive);
        } else result.tab = Tabs(model.tabs, model.tab, {}, model.interactive, model.tint);
        const auto items = model.componentView ? model.components : model.items;
        const Rect list = FamilyNow() == Family::Skyrim ? Rect{235, 128, 220, 455} :
                          FamilyNow() == Family::Starfield ? Rect{52.0F / 1.5F, 128.0F / 1.5F, 426.5F / 1.5F, 500} :
                          Rect{40, 135, Width() * 0.43F, 465};
        frames::Panel(list.x - 5, list.y - 6, list.width + 10, list.height + 12, ink);
        result.list = List(list, items, *model.list, nav, true, model.interactive, false, ink);
        const float center = Width() - 205;
        if (model.componentView) {
            float full = 0;
            for (const auto& owner : model.owners) full += WrappedHeight(16, 290, owner) + 5;
            const Rect box{center - 150, 160, 300, 450};
            float y = box.y - Scroll("##inventory-owners", box, full, ink, model.interactive, true);
            kit::Canvas()->PushClipRect(At(box.x, box.y), At(box.x + box.width - 6, box.y + box.height), true);
            for (const auto& owner : model.owners) y = Wrapped(box.x, y, 16, 290, owner, ink, false, Align::Left) + 5;
            kit::Canvas()->PopClipRect();
        } else {
            if (model.doll) Doll(*model.doll, center, 145, ink);
            const int selected = model.list->Selected();
            if (selected >= 0 && selected < static_cast<int>(items.size())) {
                const auto& item = items[static_cast<std::size_t>(selected)];
                const float top = DrawCard(item, center, 619, ink, model.doll ? 220.0F : 400.0F, model.interactive, FLT_MAX, CardMode::Interactive);
                if (!model.doll) Effects(item.effects, center, top - 9, ink);
                else Effects(item.effects, center, 124, ink);
            }
        }
        if (model.interactive) result.hint = ScreenHints(model.hints, ink);
        return result;
    }

    view::ModalResult Quantity(const view::QuantityModal& modal, rules::Quantity& quantity, const view::Nav& nav, const view::QuantityTotal& total) {
        return QuantityDraw(modal, quantity, nav, 0, false, total);
    }

    view::ModalResult PipBoyQuantity(std::string_view header, rules::Quantity& quantity, const view::Nav& nav, ImU32 tint) {
        return QuantityDraw({header}, quantity, nav, tint, true, {});
    }

    int Confirm(const view::ConfirmModal& modal, int& selected, const view::Nav& nav) {
        const int count = static_cast<int>(modal.buttons.size());
        const auto available = [&](int i) { return i != modal.disabled; };
        selected = MoveOption(selected, nav.dy, count, available);
        const float width = ModalWidth();
        const float body = WrappedHeight(18, width - 50, modal.item) + 5 + WrappedHeight(15, width - 50, modal.warning) + (modal.value.empty() ? 0 : 33);
        const float bodyHeight = std::min(body, 550 - std::min(count, 9) * 32.0F);
        const auto box = Modal(width, 75 + bodyHeight + std::min(count, 9) * 32.0F, modal.header);
        const auto ink = Ink();
        const Rect content{box.x + 20, box.y + 51, width - 40, bodyHeight};
        float y = content.y - Scroll("##confirm-body", content, body, ink, true, true);
        kit::Canvas()->PushClipRect(At(content.x, content.y), At(content.x + content.width - 5, content.y + content.height), true);
        y = Wrapped(Width() / 2, y, 18, width - 50, modal.item, ink, false, Align::Center);
        y = Wrapped(Width() / 2, y + 5, 15, width - 50, modal.warning, ink, false, Align::Center);
        if (!modal.value.empty()) {
            Icon(modal.currency, Width() / 2 - 65, y + 12, 20, ink);
            Text(Width() / 2, y, 22, modal.value, ink, Align::Center);
            y += 33;
        }
        kit::Canvas()->PopClipRect();
        y = content.y + content.height + 8;
        const int visible = std::max(1, static_cast<int>((box.y + box.height - 15 - y) / 32));
        const int first = std::max(0, selected - visible + 1);
        for (int i = first; i < count && i < first + visible; ++i) {
            const Rect row{box.x + 20, y, width - 40, 29};
            const auto color = Fade(ink, available(i) ? 1.0F : 0.3F);
            Selection(row, i == selected, true, color, true);
            const auto text = i == selected ? Fade(frames::OnHighlight(ink), available(i) ? 1.0F : 0.3F) : color;
            Text(Width() / 2, TextTop(y, row.height, 17, false), 17, modal.buttons[static_cast<std::size_t>(i)], text, Align::Center, false, width - 55);
            if (available(i) && Click(row)) { selected = i; return i; }
            y += 32;
        }
        if (nav.cancel) return count - 1;
        if (nav.accept && selected >= 0 && available(selected)) return selected;
        return -1;
    }

    view::RepairPress ConfirmPanel(const view::RepairModal& modal, int& selected, const view::Nav& nav, float threshold) {
        const int count = static_cast<int>(modal.options.size());
        const auto enabled = [&](int i) { return modal.options[static_cast<std::size_t>(i)].enabled; };
        const auto shown = [&](int i) {
            const auto& way = modal.options[static_cast<std::size_t>(i)];
            return way.enabled || !way.components.empty() || !way.costs.empty();
        };
        selected = rules::MoveRepairWay(selected, nav.dy, count, enabled, shown);
        const auto* option = count > 0 ? &modal.options[static_cast<std::size_t>(selected)] : nullptr;
        const bool condition = modal.before >= 0;
        const float width = ModalWidth();
        constexpr float kLine = 20;
        // Costs of the tallest option, so the box keeps its size while the selection moves.
        float costs = 0;
        for (const auto& choice : modal.options) costs = std::max(costs, static_cast<float>(choice.components.size() + choice.costs.size()) * kLine);
        float sources = 0;
        for (const auto& source : modal.sources) sources += static_cast<float>(std::max<std::size_t>(source.components.size(), 1)) * kLine + 5;
        const float subtitle = modal.subtitle.empty() ? 0 : WrappedHeight(15, width - 40, modal.subtitle) + 4;
        const float head = 51 + subtitle + (condition ? 40 : 0) + std::min(count, 7) * 32.0F;
        const float detail = costs + sources + 7 + WrappedHeight(14, width - 50, modal.notice);
        const auto box = Modal(width, head + detail + 12, modal.header);
        const auto ink = Ink();
        float y = box.y + 51;
        if (subtitle > 0) y = Wrapped(Width() / 2, y, 15, width - 40, modal.subtitle, ink, false, Align::Center) + 4;
        if (condition) {
            EquipmentCondition(box.x + 30, y + 17, (width - 110) / 2, modal.before, ink, threshold);
            Text(Width() / 2, y, 22, ">", ink, Align::Center);
            y += 40;
        }
        auto press = view::RepairPress::None;
        const int first = std::max(0, selected - 6);
        for (int i = first; i < count && i < first + 7; ++i) {
            const auto& choice = modal.options[static_cast<std::size_t>(i)];
            const Rect row{box.x + 20, y, width - 40, 29};
            const auto color = Fade(ink, choice.enabled ? 1.0F : 0.3F);
            Selection(row, i == selected, true, color, true);
            const auto text = i == selected ? Fade(frames::OnHighlight(ink), choice.enabled ? 1.0F : 0.3F) : color;
            Text(row.x + 8, TextTop(y, row.height, 16, false), 16, choice.label, text, Align::Left, false, row.width - 75);
            Text(row.x + row.width - 8, TextTop(y, row.height, 15, false), 15, choice.target, text, Align::Right, false, 65);
            if (shown(i) && Click(row)) {
                selected = i;
                if (choice.enabled) press = view::RepairPress::Confirm;
            }
            y += 32;
        }
        option = count > 0 ? &modal.options[static_cast<std::size_t>(selected)] : nullptr;
        if (condition) EquipmentCondition(Width() / 2 + 25, box.y + 51 + subtitle + 17, (width - 110) / 2, option && option->enabled ? option->after : modal.before, ink, threshold);

        const Rect content{box.x + 20, y, width - 40, std::max(1.0F, box.y + box.height - 12 - y)};
        const float full = (option ? static_cast<float>(option->components.size() + option->costs.size()) * kLine : 0) + sources + 7 + WrappedHeight(14, width - 50, modal.notice);
        if (count == 0 && nav.dy != 0) {
            auto* storage = ImGui::GetStateStorage();
            const auto id = ImGui::GetID("##repair-costs");
            storage->SetFloat(id, storage->GetFloat(id) + static_cast<float>(nav.dy) * kLine);
        }
        y -= Scroll("##repair-costs", content, full, ink, true, true);
        kit::Canvas()->PushClipRect(At(content.x, content.y), At(content.x + content.width - 5, content.y + content.height), true);
        const auto component = [&](const view::ConfirmComponent& c, float x, float top, float room) {
            const auto label = rules::ComponentText(c.name, c.need, c.have);
            const auto color = Fade(ink, rules::ComponentShort(c.need, c.have) ? 0.4F : 1.0F);
            Text(x, top, 14, label, color, Align::Left, false, room - (c.favorite ? 18 : 0) - (c.locked ? 18 : 0));
            float icon = x + std::min(TextWidth(14, label), room - (c.favorite ? 18 : 0) - (c.locked ? 18 : 0)) + 11;
            if (c.favorite) Icon("item.tagged", icon, top + 9, 14, color), icon += 18;
            if (c.locked) Icon("item.locked", icon, top + 9, 14, color);
        };
        if (option) {
            for (const auto& cost : option->components) component(cost, box.x + 25, y, width - 50), y += kLine;
            for (const auto& cost : option->costs)
                Text(box.x + 25, y, 14, cost, Fade(ink, option->costsShort ? 0.4F : 1.0F), Align::Left, false, width - 50), y += kLine;
        }
        const float mid = Width() / 2;
        for (const auto& source : modal.sources) {
            Text(mid - 6, y, 14, rules::SourceText(source.name, source.count), ink, Align::Right, false, width / 2 - 30);
            if (source.components.empty()) y += kLine;
            const bool named = !source.name.empty();  // the engine's repair refusal has none
            for (const auto& c : source.components) component(c, named ? mid + 6 : box.x + 25, y, named ? width / 2 - 30 : width - 50), y += kLine;
            y += 5;
        }
        Wrapped(Width() / 2, y + 7, 14, width - 50, modal.notice, ink, false, Align::Center);
        kit::Canvas()->PopClipRect();

        const bool ready = count == 0 || (option && option->enabled);
        std::array<view::Hint, 4> hints{};
        std::array<view::RepairPress, 4> meaning{};
        std::size_t used = 0;
        const auto add = [&](view::Hint hint, view::RepairPress what) { hints[used] = hint, meaning[used++] = what; };
        add({FUSIONUI_PAD_A, "Space", modal.confirm, ready}, view::RepairPress::Confirm);
        if (modal.alt) add({FUSIONUI_PAD_X, "R", modal.alt}, view::RepairPress::Alt);
        if (modal.alt2) add({FUSIONUI_PAD_Y, "T", modal.alt2}, view::RepairPress::Alt2);
        if (modal.cancel) add({FUSIONUI_PAD_B, "Tab", modal.cancel}, view::RepairPress::Cancel);
        const int clicked = ScreenHints(std::span(hints.data(), used), ink);
        if (clicked >= 0) press = meaning[static_cast<std::size_t>(clicked)];
        else if (modal.cancel && nav.cancel) press = view::RepairPress::Cancel;
        else if (nav.accept || ImGui::IsKeyPressed(ImGuiKey_Space, false)) press = view::RepairPress::Confirm;
        else if (modal.alt && (ImGui::IsKeyPressed(ImGuiKey_R, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceLeft, false))) press = view::RepairPress::Alt;
        else if (modal.alt2 && (ImGui::IsKeyPressed(ImGuiKey_T, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceUp, false))) press = view::RepairPress::Alt2;
        return press == view::RepairPress::Confirm && !ready ? view::RepairPress::None : press;
    }

    view::ListResult InventoryPanel(view::Side side, const view::Panel& panel, std::span<const view::Item> items,
                                    view::ListModel& model, bool focused, const view::Nav& nav, bool prices) {
        return DrawPanel(side, panel, items, model, focused, nav, prices, true);
    }

    int TabBar(std::span<const std::string> tabs, int selected, std::span<const bool> enabled) {
        int direction = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_Z) || common::PadPressed(FUSIONUI_PAD_LB)) --direction;
        if (ImGui::IsKeyPressed(ImGuiKey_C) || common::PadPressed(FUSIONUI_PAD_RB)) ++direction;
        const int moved = rows::NextTab(selected, direction, static_cast<int>(tabs.size()), enabled);
        if (FamilyNow() == Family::Skyrim || FamilyNow() == Family::Starfield) {
            const int clicked = Categories(tabs, selected, enabled, true);
            return clicked >= 0 ? clicked : moved;
        }
        const float width = (Width() - 100) / static_cast<float>(std::max<std::size_t>(1, tabs.size()));
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            const float x = 50 + static_cast<float>(i) * width;
            const bool active = static_cast<int>(i) == selected, available = Enabled(enabled, static_cast<int>(i));
            const auto ink = Fade(Ink(), available ? active ? 1.0F : 0.6F : 0.25F);
            Text(x + width / 2, 62, active ? 20.0F : 17.0F, FnvCaps(tabs[i]), ink, Align::Center, active, width - 8);
            if (active) Line(x + 4, 91, x + width - 4, 91, ink, Classic() ? 2.0F : 1.0F);
            if (available && Click({x, 55, width, 39})) return static_cast<int>(i);
        }
        return moved;
    }

    float ItemCard(const view::Item& item, float centerX, float bottom, view::CardLook look, float threshold) {
        return DrawCard(item, centerX / hudDraw::Scale(), bottom / hudDraw::Scale(), Ink(), look == view::CardLook::Inspect ? 520.0F : 450.0F, true, FLT_MAX,
                        look == view::CardLook::Inspect ? CardMode::Bench : CardMode::Details, threshold) * hudDraw::Scale();
    }

    void EffectLines(std::span<const view::Effect> effects, float centerX, float bottom) {
        Effects(effects, centerX / hudDraw::Scale(), bottom / hudDraw::Scale(), Ink());
    }

    void WorkbenchItems(const view::WorkbenchList& list) {
        const auto ink = Ink();
        const float scale = hudDraw::Scale(), x = list.x / scale, width = list.width / scale;
        // FallUI's workbench list: narrow numeric columns, and a name with its subtitle in one stock row.
        constexpr float kCellWidth = 30;
        auto metrics = rows::Rows(FamilyNow());
        if (!list.title.empty() || !list.headings.empty() || list.search) {
            const float y = list.headingTop / scale;
            const float headings = static_cast<float>(list.headings.size()) * kCellWidth;
            const float title = list.title.empty() ? 0 : TextWidth(12, list.title, false) + 8;
            const float field = std::clamp(width - 26 - headings - title, 60.0F, 160.0F);
            const float titleX = list.search ? SearchField(x + 8, y - 2, field, *list.search, list.searchHint, list.searchActive, ink) + 8 : x + 12;
            Text(titleX, y, 12, list.title, Fade(ink, 0.7F), Align::Left, false, std::max(20.0F, x + width - 16 - headings - titleX));
            float right = x + width - 10;
            const float bottom = list.rows.empty() ? y + 14 : list.rows.front().top / scale;
            for (auto heading = list.headings.rbegin(); heading != list.headings.rend(); ++heading, right -= kCellWidth) {
                Text(right, y, 12, *heading, Fade(ink, 0.7F), Align::Right, false, kCellWidth - 4);
                if (list.columnDividers) Line(right - kCellWidth + 1, y, right - kCellWidth + 1, bottom, Fade(ink, 0.3F));
            }
        }
        for (const auto& row : list.rows) {
            const Rect target{x, row.top / scale, width, row.height / scale};
            metrics.font = std::min(rows::Rows(FamilyNow()).font, target.height * (row.subtitle.empty() ? 0.68F : 0.6F));
            const float lines = metrics.font * (row.subtitle.empty() ? 1.0F : 1.62F);
            Selection(target, row.selected, true, ink, true);
            ItemRow(target, row.item, row.selected, ink, 0, metrics, target.y + (target.height - lines) / 2 - metrics.font * 0.1F,
                    row.subtitle, kCellWidth, false, list.iconScale, list.columnDividers);
        }
        if (!list.notice.empty()) Text(x + 12, list.headingTop / scale + 22, 14, list.notice, Fade(ink, 0.8F), Align::Left, false, width - 24);
        for (const auto& card : list.perkCards) {
            const auto box = [&](const view::StageRect& r) { return Rect{r.x0 / scale, r.y0 / scale, (r.x1 - r.x0) / scale, (r.y1 - r.y0) / scale}; };
            const auto requirement = box(card.requirementBox), name = box(card.nameBox), lock = box(card.lockBox);
            Text(requirement.x, requirement.y, std::min(14.0F, requirement.height), card.requirement, ink, Align::Left, true, requirement.width);
            Text(name.x + name.width / 2, name.y, std::min(14.0F, name.height), card.name, ink, Align::Center, true, name.width);
            if (card.locked) Icon("item.locked", lock.x + lock.width / 2, lock.y + lock.height / 2, std::min(lock.width, lock.height), ink);
        }
        if (!list.rows.empty()) {
            const float mid = x + width / 2, top = list.rows.front().top / scale - 2;
            const float bottom = (list.rows.back().top + list.rows.back().height) / scale + 2;
            if (list.moreAbove) kit::Canvas()->AddTriangleFilled(At(mid - 6, top), At(mid + 6, top), At(mid, top - 6), ink);
            if (list.moreBelow) kit::Canvas()->AddTriangleFilled(At(mid - 6, bottom), At(mid + 6, bottom), At(mid, bottom + 6), ink);
            constexpr float kSize = 14, kGap = 14, kLine = 20;
            const auto entryWidth = [&](const view::ModEffect& e) {
                return (e.value.text.empty() ? 0 : TextWidth(kSize, e.value.text) + 4) + TextWidth(kSize, e.label, false);
            };
            float y = bottom + (list.moreBelow ? 12 : 6);
            for (std::size_t first = 0; first < list.modEffects.size(); y += kLine) {
                std::size_t end = first + 1;
                float line = entryWidth(list.modEffects[first]);
                for (; end < list.modEffects.size() && line + kGap + entryWidth(list.modEffects[end]) <= width; ++end)
                    line += kGap + entryWidth(list.modEffects[end]);
                float at = mid - line / 2;
                for (; first < end; ++first) {
                    const auto& e = list.modEffects[first];
                    if (!e.value.text.empty()) {
                        Text(at, y, kSize, e.value.text, e.value.Ink(), Align::Left, true);
                        at += TextWidth(kSize, e.value.text) + 4;
                    }
                    Text(at, y, kSize, e.label, ink, Align::Left, false);
                    at += TextWidth(kSize, e.label, false) + kGap;
                }
            }
        }
    }
}
