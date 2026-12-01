#include "styles/common/Menus.h"
#include "styles/Controls.h"
#include "styles/Frames.h"
#include "core/MenuStyles.h"
#include "fusionui/fo76/Theme.h"
#include <numbers>

namespace fusionui::styles::menus {
    namespace {
        using namespace hudDraw;
        using namespace controls;
        using modern::theme::Family;
        namespace view = screens::mainmenu;
        namespace layout = core::mainmenu;
        Family CurrentFamily() { return modern::theme::CurrentAppearance().family; }
        bool Classic() { return CurrentFamily() == Family::Fallout3 || CurrentFamily() == Family::NewVegas; }
        // The title list FO4's MainMenu.swf draws: plain HUD-colour rows on the centred stage, the selected one a solid HUD-colour
        // box with black text, no shadows and no icons (MainMenuListEntry.SetEntryText).
        bool Fo4Title(const view::List& list) { return CurrentFamily() == Family::Fallout4 && list.kind == view::Kind::Title; }
        bool Fo4Categories(const view::List& list) { return CurrentFamily() == Family::Fallout4 && list.categories; }
        // MainMenu.swf is authored white and the engine multiplies the whole movie by the HUD colour: an authored grey is
        // that fraction of the HUD colour.
        ImU32 Shade(ImU32 ink, float fraction) {
            const auto c = ImGui::ColorConvertU32ToFloat4(ink);
            return ImGui::ColorConvertFloat4ToU32({c.x * fraction, c.y * fraction, c.z * fraction, c.w});
        }
        core::menus::ListMetrics Metrics(const view::List& list);
        float Width() { return ImGui::GetIO().DisplaySize.x / Px(1); }

        // A solid plate's drop shadow, under the plate.
        void PlateShadow(Rect box, ImU32 ink) {
            fo76::ShadowLayers(kMenuShadow, static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255, [&](ImVec2 offset, ImU32 shade) {
                kit::Canvas()->AddRectFilled({At(box.x, box.y).x + offset.x, At(box.x, box.y).y + offset.y},
                                             {At(box.x + box.width, box.y + box.height).x + offset.x, At(box.x + box.width, box.y + box.height).y + offset.y}, shade);
            });
        }

        void Mark(Rect box, ImU32 ink) {
            if (CurrentFamily() == Family::Fallout4) {
                PlateShadow(box, ink);
                Box(box.x, box.y, box.width, box.height, ink);
            }
            else if (Classic()) {
                Box(box.x, box.y, box.width, box.height, Fade(ink, 40.0F / 255));
                kit::Canvas()->AddRect(At(box.x, box.y), At(box.x + box.width, box.y + box.height), ink, 0, 0, Px(1));
            } else if (CurrentFamily() == Family::Fallout76) {
                // FO76's settings / pause selection: an opaque gold plate, light in the middle, gold at its edge (in the scheme's gold).
                const float a = static_cast<float>(ink >> IM_COL32_A_SHIFT) / 255, s = Scale();
                fo76::RadialRect(box.x * s, box.y * s, (box.x + box.width) * s, (box.y + box.height) * s, Fade(fo76::theme::Hud(fo76::theme::GoldLight), a),
                                 Fade(fo76::theme::Hud(fo76::theme::Gold), a));
            } else if (CurrentFamily() == Family::Skyrim) {
                Line(box.x + 6, box.y + box.height - 2, box.x + box.width - 6, box.y + box.height - 2, ink);
                frames::Diamond(box.x + box.width, box.y + box.height / 2, 3, ink);
            } else {
                Box(box.x, box.y, box.width, box.height, Fade(ink, 0.15F));
                Box(box.x, box.y, 2, box.height, ink);
            }
        }

        void Spinner(float x, float y, float radius, float seconds, ImU32 ink) {
            const int phase = static_cast<int>(std::floor(std::fmod(std::max(0.0F, seconds), 1.0F) * 12));
            for (int i = 0; i < 12; ++i) {
                const float angle = static_cast<float>(i) * std::numbers::pi_v<float> / 6;
                const float alpha = 0.15F + static_cast<float>((i + 12 - phase) % 12) / 12 * 0.85F;
                Line(x + std::cos(angle) * radius * 0.55F, y + std::sin(angle) * radius * 0.55F,
                     x + std::cos(angle) * radius, y + std::sin(angle) * radius, Fade(ink, alpha), 2);
            }
        }

        float Paragraph(float x, float y, float font, float width, float height, std::string_view text, ImU32 ink, bool bold, kit::Align align = kit::Align::Left) {
            for (int i = 0; i < 4; ++i) {
                const float needed = WrappedHeight(font, width, text, bold);
                if (needed <= height) break;
                font *= height / needed;
            }
            return Wrapped(x, y, font, width, text, ink, bold, align);
        }
    }

    namespace {
        core::menus::ListMetrics Metrics(const view::List& list) {
            if (Fo4Categories(list)) return core::menus::kFo4Categories;
            return core::menus::MainMetrics(CurrentFamily(), list.kind == view::Kind::Title, static_cast<int>(list.rows.size()), Width());
        }
    }

    std::vector<layout::Box> RowBoxes(const view::List& list) {
        auto boxes = core::menus::MainBoxes(Metrics(list), static_cast<int>(list.rows.size()), list.selected);
        // FO3 / FNV box each row around its text, all ending on the column's right edge, so the labels read right-justified.
        if (Classic()) for (std::size_t i = 0; i < boxes.size(); ++i)
            boxes[i].x0 = boxes[i].x1 - std::min(520.0F, TextWidth(19, list.rows[i].label, false) + 24 + (list.rows[i].image.empty() ? 0 : 26) +
                                                             (list.rows[i].busy ? 25 : 0));
        const float scale = Scale();
        for (auto& box : boxes) { box.x0 *= scale; box.x1 *= scale; box.y0 *= scale; box.y1 *= scale; }
        return boxes;
    }

    view::ListResult DrawList(const view::List& list) {
        const bool fo4Title = Fo4Title(list), fo4Categories = Fo4Categories(list), fo4Stage = fo4Title || fo4Categories;
        Anchor(fo4Stage ? Edge::Center : Edge::Left);
        // Starfield's MainPanelListEntry text has no shadow on its plates.
        ShadowScope soft(fo4Stage || CurrentFamily() == Family::Starfield ? TextShadow::None : TextShadow::Soft);
        const auto ink = fo76::theme::MenuInk();
        const bool title = list.kind == view::Kind::Title;
        const auto metrics = Metrics(list);
        // SettingsCategoryListEntry stands in the same bracket box as the save and option lists.
        if (fo4Categories) frames::Panel(457.35F, 289.6F, 368, 308, ink, true);
        // MainListPanel_49: MainPanel_mc (359, 412) holds the 159.45 x 327 bracket box (the 258-tall hit area scaled 1.267) at
        // (-67, -142), 11 left of the rows.
        if (fo4Title) frames::Panel(292, 270, 159.45F, 327, ink, true);
        const auto boxes = fusionui::styles::menus::RowBoxes(list);
        view::ListResult result;
        kit::Canvas()->PushClipRect(At(0, metrics.top), At(Width(), metrics.bottom), true);
        for (std::size_t i = 0; i < list.rows.size(); ++i) {
            const auto& row = list.rows[i];
            const auto& box = boxes[i];
            const Rect rect{box.x0 / Scale(), box.y0 / Scale(), (box.x1 - box.x0) / Scale(), (box.y1 - box.y0) / Scale()};
            if (rect.y < metrics.top || rect.y + rect.height > metrics.bottom + 0.01F) continue;
            if (Hover(rect)) { result.hovered = static_cast<int>(i); if (!row.disabled && Click(rect)) result.clicked = static_cast<int>(i); }
            const bool selected = static_cast<int>(i) == list.selected;
            const bool skyrim = CurrentFamily() == Family::Skyrim;
            float font = metrics.font;
            if (skyrim && !selected) font = title ? 20.0F : 16.0F;
            // Starfield's MainPanelListEntry: every row on a 20% plate; the selected one solid with black text.
            const bool starfield = CurrentFamily() == Family::Starfield;
            const bool black = (CurrentFamily() == Family::Fallout4 || starfield) && selected;
            const bool onGold = CurrentFamily() == Family::Fallout76 && selected;
            auto color = Fade(black ? IM_COL32_BLACK : onGold ? fo76::theme::DarkOnGold : ink, row.disabled ? 0.3F : row.minor && !fo4Stage ? 0.8F : 1.0F);
            if (fo4Stage && row.disabled) color = Shade(ink, (selected ? 0x22 : 0x44) / 255.0F);
            if (starfield) {
                Box(rect.x, rect.y, rect.width, rect.height - 1, modern::theme::Backing(IM_COL32(16, 27, 39, 0)));
                Box(rect.x, rect.y, rect.width, rect.height - 1, Fade(ink, selected ? (row.disabled ? 0.3F : 1.0F) : 0.2F));
            }
            else if (fo4Stage && selected) Box(rect.x, rect.y, rect.width, rect.height - (fo4Title ? 1.2F : 0.0F), Fade(ink, row.disabled ? 0.35F : 1.0F));
            else if (selected) Mark(rect, Fade(ink, row.disabled ? 0.3F : 1.0F));
            // FO4's textField: x 12, 125 wide, shrinking long labels to fit.
            float left = rect.x + 12, right = fo4Title ? left + 121 : rect.x + rect.width - 12;
            if (!row.image.empty() && !fo4Stage) { Icon(row.image, left + 8, rect.y + rect.height / 2, 16, color); left += 26; }
            if (row.busy) { Spinner(right - 8, rect.y + rect.height / 2, 8, static_cast<float>(ImGui::GetTime()), color); right -= 25; }
            Text(left, rect.y + (rect.height - font) / 2 - 1, font, row.label, color, kit::Align::Left,
                 skyrim ? selected : CurrentFamily() == Family::Starfield, right - left);
        }
        kit::Canvas()->PopClipRect();
        return result;
    }

    namespace {
        // FO4's MainMenu.swf pages on the centred 1280 stage, each list in the bracket box ShowSecondPanelBackground draws at
        // (457.35, 289.6) 368 x 308. BSScrollingList stacks its entries from its border's y:
        //  - saves: SaveLoadHolder_mc (446, 97) puts PlayerInfo_tf (bold 17) at (477.5, 297.5), the screenshot width-fitted
        //    into and masked by ScreenshotSizer_mc (472.5, 325.45, 336 x 126), and three 327.5 x 26 SaveLoadListEntry rows
        //    from (471, 481.45): location (19) at 7.5, play time right-aligned to the row's edge. Without rows (Continue)
        //    the level, location and time fields stand there instead;
        //  - characters: CharacterSelectList_mc, the same list at (471, 473.35);
        //  - options: OptionsPanel_mc's List_mc, eight 330 x 26 SettingsOptionItems 0.6 apart from (471.4, 325), the label
        //    at 12 and the value widget at 210 (a stepper's 96-wide text with its arrows against the text, ON / OFF
        //    centred in 51, a slider's track 213-318);
        //  - controls: ControlsPanel_mc's List_mc, eight 327.5 x 26.1 InputMappingListEntries 1.2 apart from (470.75, 292),
        //    the key centred in 71 at 228.
        // ConfirmPanel_mc's question is bold 23 centred at y 612, the hint bar at y 650. The tall save page moves the whole
        // box up to y 150 for ten rows and asks its question above the box.
        // SaveLoadList's ScrollUp / ScrollDown: a 13.5 x 6 chevron in a 14 x 18 hit box at (7.5, -11) from the list's
        // origin, the down one turned about (21, 104.5); each shows while rows lie past its end and a click scrolls.
        bool ScrollArrow(float x, float y, bool up, ImU32 ink) {
            const float s = up ? 1.0F : -1.0F;
            Line(x + s * 1.45F, y + s * 7.5F, x + s * 7.25F, y + s * 2.35F, ink, 1.9F);
            Line(x + s * 7.25F, y + s * 2.35F, x + s * 13.05F, y + s * 7.5F, ink, 1.9F);
            return Click(up ? Rect{x, y - 1, 14, 18} : Rect{x - 14, y - 17, 14, 18});
        }

        view::SettingsResult Fo4Page(const view::SettingsPage& page, const fo4::Nav& nav) {
            Anchor(Edge::Center);
            ShadowScope none(TextShadow::None);
            const auto ink = common::HudColor();
            const bool saves = page.category < 0, characters = !saves && page.categories.empty(), tall = saves && page.tallSaves;
            const int visible = saves || characters ? (tall ? 10 : 3) : 8;
            const float dy = tall ? 150 - 289.6F : 0;
            // ShowSecondPanelBackground: the box is 368 x 308 for every page; only the ten-row save list and character list stretch it.
            // Shaded like the main panel (the engine wires it for Load; Settings match), except character select, which it leaves bare.
            frames::Panel(457.35F, 289.6F + dy, 368, 308 + (saves || characters ? visible - 3 : 0) * 26.0F, ink, !characters);
            if (saves) {
                if (!page.categories.empty()) Text(477.5F, 297.5F + dy, 17, page.categories[0], ink, kit::Align::Left, true, 331);
                const Rect shot{472.5F, 325.45F + dy, 336, 126};
                if (page.preview && page.previewWidth > 0 && page.previewHeight > 0) {
                    const float h = shot.width * page.previewHeight / page.previewWidth, y = shot.y + (shot.height - h) / 2;
                    kit::Canvas()->PushClipRect(At(shot.x, shot.y), At(shot.x + shot.width, shot.y + shot.height), true);
                    kit::Canvas()->AddImage(page.preview, At(shot.x, y), At(shot.x + shot.width, y + h));
                    kit::Canvas()->PopClipRect();
                }
                if (page.rows.empty()) {
                    // SavePage's lines after the name: LevelText_tf, LocationText_tf, SaveTime_tf.
                    constexpr float top[] = {476.7F, 542.85F, 524.7F}, size[] = {17, 20, 17};
                    for (std::size_t i = 1; i < page.categories.size() && i < 4; ++i)
                        Text(478, top[i - 1] + dy, size[i - 1], page.categories[i], ink, kit::Align::Left, i != 3, 333);
                }
            }
            const Rect list = saves ? Rect{471, 481.45F + dy, 327.5F, 26} : characters ? Rect{471, 473.35F, 327.5F, 26} :
                              page.controls ? Rect{470.75F, 292, 327.5F, 26.1F} : Rect{471.4F, 325, 330, 26};
            const float pitch = list.height + (saves || characters ? 0.0F : page.controls ? 1.2F : 0.6F);
            std::vector<bool> disabled;
            for (const auto& row : page.rows) disabled.push_back(row.disabled);
            const int count = static_cast<int>(page.rows.size());
            view::SettingsResult result{layout::StepSelection(page.selected, nav.dy, disabled), page.scroll};
            if (Hover({list.x, list.y, list.width, visible * pitch}) && ImGui::GetIO().MouseWheel)
                result.selected = layout::StepSelection(result.selected, ImGui::GetIO().MouseWheel > 0 ? -1 : 1, disabled);
            if (saves || characters) {
                const float top = list.y - 5, bottom = list.y + visible * pitch + 21.5F;
                if (page.scroll > 0 && ScrollArrow(list.x + 7.5F, top - 11, true, ink))
                    result.selected = layout::StepSelection(result.selected, -1, disabled);
                if (page.scroll + visible < count && ScrollArrow(list.x + 21, bottom, false, ink))
                    result.selected = layout::StepSelection(result.selected, 1, disabled);
            }
            result.scroll = layout::ScrollFor(result.selected, page.scroll, count, visible);
            for (int i = result.scroll; i < count && i < result.scroll + visible; ++i) {
                const auto& row = page.rows[static_cast<std::size_t>(i)];
                const Rect box{list.x, list.y + (i - result.scroll) * pitch, list.width, list.height};
                const auto delta = ImGui::GetIO().MouseDelta;
                if (!row.disabled && Hover(box) && (delta.x || delta.y)) result.selected = i;
                if (!row.disabled && row.kind == view::Setting::Kind::Info && Click(box)) result.pressed = i;
                const bool selected = i == result.selected;
                if (selected) Box(box.x, box.y, box.width, box.height, ink);
                const auto color = Fade(selected ? IM_COL32_BLACK : ink, row.disabled ? 0.3F : 1.0F);
                if (saves || characters) {
                    Text(box.x + 9.5F, box.y + 4, 19, row.label, color, kit::Align::Left, false, 220);
                    if (!row.options.empty()) Text(box.x + box.width - 3, box.y + 4.5F, 19, row.options[0], color, kit::Align::Right, false, 99.5F);
                    continue;
                }
                Text(box.x + 14, box.y + 4, 19, row.label, color, kit::Align::Left, false, page.controls ? 205.0F : 187.0F);
                if (row.kind == view::Setting::Kind::Info) {
                    if (!row.options.empty()) Text(box.x + 263.5F, box.y + 4, 19, row.options[0], color, kit::Align::Center, false, 71);
                    continue;
                }
                if (row.kind == view::Setting::Kind::Slider) {
                    frames::Bar(box.x + 213, box.y + 11, 105, 4, row.fraction, color);
                    continue;
                }
                const bool toggle = row.kind == view::Setting::Kind::Toggle;
                const auto value = toggle ? std::string_view(row.value ? page.onLabel : page.offLabel) :
                    row.value >= 0 && row.value < static_cast<int>(row.options.size()) ? std::string_view(row.options[static_cast<std::size_t>(row.value)]) : std::string_view{};
                const float mid = box.x + 266.5F;
                Text(mid, box.y + 4.6F, 19, value, color, kit::Align::Center, false, toggle ? 51.0F : 96.0F);
                int change = selected ? nav.dx : 0;
                if (!toggle) {
                    const float half = std::min(48.0F, TextWidth(19, value, false) / 2);
                    Text(mid - half - 4, box.y + 4, 19, "<", color, kit::Align::Right);
                    Text(mid + half + 6, box.y + 4, 19, ">", color);
                    if (Click({mid - half - 20, box.y, 18, box.height})) change = -1;
                    if (Click({mid + half + 2, box.y, 18, box.height})) change = 1;
                }
                int updated = layout::StepValue(row.value, change, toggle ? 2 : static_cast<int>(row.options.size()));
                if (toggle && ((selected && nav.accept) || Click(box))) updated = row.value ? 0 : 1;
                if (!row.disabled && updated != row.value) { result.changed = i; result.value = updated; }
            }
            if (!page.prompt.empty()) Text(640, tall ? 116.0F : 612.4F, 23, page.prompt, ink, kit::Align::Center, true, 1000);
            result.back = nav.cancel;
            result.hint = Hints(page.hints, 650, ink, true, 640);
            if (result.hint >= 0 && page.hints[static_cast<std::size_t>(result.hint)].padButton == FUSIONUI_PAD_B) result.back = true;
            return result;
        }
    }

    namespace {
        // Starfield's settings panel (settingspanel.swf, measured on the game's Controls page): "SETTINGS" set upright
        // up the left edge over diagonal white hatching, the page's name above full-width rows: each a slate plate 2
        // apart, the label in Grotesk, the value in capitals at the right with filled arrows where it can step, a thin
        // slider track; the selected row solid white with black type. The categories stand left of the rows on the
        // same plates, as Starfield's settings list does. Hints centred at the bottom.
        view::SettingsResult StarfieldPage(const view::SettingsPage& page, const fo4::Nav& nav) {
            Anchor(Edge::Left);
            ShadowScope none(TextShadow::None);
            const auto ink = fo76::theme::MenuInk();
            constexpr ImU32 kSlate = IM_COL32(0x3A, 0x43, 0x48, 235), kTrack = IM_COL32(0x52, 0x5B, 0x60, 255);
            auto* list = kit::Canvas();
            // The hatching (370..1275 of 2160 at 80..133 in the 4K capture) and the upright title.
            list->PushClipRect(At(40, 184), At(66, 633), true);
            for (float y = 184 - 26; y < 633; y += 31) {
                const ImVec2 band[]{At(40, y), At(66, y + 26), At(66, y + 38), At(40, y + 12)};
                list->AddConvexPolyFilled(band, 4, ink);
            }
            list->PopClipRect();
            {
                const std::string_view title = "SETTINGS";
                const float size = 26, em = core::styles::FontEm(Family::Starfield, true), width = TextWidth(size, title, true);
                const int first = list->VtxBuffer.Size;
                const ImVec2 pivot = At(53, 42 + width / 2);
                list->AddText(Font(true), Px(size * em), {pivot.x - Px(width) / 2, pivot.y - Px(size * em) / 2}, ink, title.data(), title.data() + title.size());
                for (int v = first; v < list->VtxBuffer.Size; ++v) {
                    auto& pos = list->VtxBuffer[v].pos;
                    pos = {pivot.x + (pos.y - pivot.y), pivot.y - (pos.x - pivot.x)};
                }
            }
            constexpr float kCatX = 100, kCatW = 140, kRowsX = 262, kTop = 98, kPitch = 36 / 1.5F;
            const float rowsW = std::min(620.0F, Width() - kRowsX - 40);
            const float label = 22 / 1.5F, value = 20 / 1.5F, emBody = core::styles::FontEm(Family::Starfield, false),
                        emBold = core::styles::FontEm(Family::Starfield, true);
            if (page.category >= 0 && page.category < static_cast<int>(page.categories.size()))
                Text(kRowsX, 49, 26, page.categories[static_cast<std::size_t>(page.category)], ink, kit::Align::Left, true, rowsW);
            for (int i = 0; i < static_cast<int>(page.categories.size()) && page.category >= 0; ++i) {
                const Rect row{kCatX, kTop + i * kPitch, kCatW, kPitch - 2};
                const bool lit = i == page.category;
                Box(row.x, row.y, row.width, row.height, lit ? ink : kSlate);
                Text(row.x + 12, row.y + (row.height - value * emBold) / 2, value, page.categories[static_cast<std::size_t>(i)],
                     lit ? IM_COL32_BLACK : ink, kit::Align::Left, true, row.width - 20);
            }
            if (page.category < 0) {
                // A save's details: its screenshot and lines where the categories stand.
                const float pw = kCatW, ph = pw * 9 / 16;
                if (page.preview && page.previewWidth > 0 && page.previewHeight > 0) {
                    const float scale = std::min(pw / page.previewWidth, ph / page.previewHeight);
                    list->AddImage(page.preview, At(kCatX, kTop), At(kCatX + page.previewWidth * scale, kTop + page.previewHeight * scale));
                }
                float y = kTop + ph + 8;
                for (const auto& line : page.categories) {
                    Text(kCatX, y, value, line, ink, kit::Align::Left, false, kCatW);
                    y += value + 6;
                }
            }
            std::vector<bool> disabled;
            for (const auto& row : page.rows) disabled.push_back(row.disabled);
            const Rect options{kRowsX, kTop, rowsW, 21 * kPitch};
            const int count = static_cast<int>(page.rows.size()), visible = static_cast<int>(options.height / kPitch);
            view::SettingsResult result{layout::StepSelection(page.selected, nav.dy, disabled), page.scroll};
            if (Hover(options) && ImGui::GetIO().MouseWheel) result.selected = layout::StepSelection(result.selected, ImGui::GetIO().MouseWheel > 0 ? -1 : 1, disabled);
            result.scroll = layout::ScrollFor(result.selected, page.scroll, count, visible);
            // The scroll rail left of the rows, its thumb the shown share.
            if (count > visible) {
                const float rail = visible * kPitch - 2, thumb = rail * visible / count, at = rail * result.scroll / count;
                Box(kRowsX - 8, kTop, 1.5F, rail, Fade(ink, 0.25F));
                Box(kRowsX - 8.5F, kTop + at, 2.5F, thumb, ink);
            }
            for (int i = result.scroll; i < count && i < result.scroll + visible; ++i) {
                const auto& row = page.rows[static_cast<std::size_t>(i)];
                const Rect box{options.x, options.y + (i - result.scroll) * kPitch, options.width, kPitch - 2};
                const auto delta = ImGui::GetIO().MouseDelta;
                if (!row.disabled && Hover(box) && (delta.x || delta.y)) result.selected = i;
                if (!row.disabled && row.kind == view::Setting::Kind::Info && Click(box)) result.pressed = i;
                const bool selected = i == result.selected;
                Box(box.x, box.y, box.width, box.height, selected ? Fade(ink, row.disabled ? 0.3F : 1.0F) : kSlate);
                const auto color = Fade(selected ? IM_COL32_BLACK : ink, row.disabled ? 0.35F : 1.0F);
                Text(box.x + 17, box.y + (box.height - label * emBody) / 2, label, row.label, color, kit::Align::Left, false, box.width * 0.6F);
                const float valueX = box.x + box.width * 0.82F, valueW = box.width * 0.3F;
                if (row.kind == view::Setting::Kind::Slider) {
                    const float x0 = valueX - valueW / 2 + 8, w = valueW, y = box.y + box.height / 2 - 1;
                    Box(x0, y, w, 2, selected ? Fade(IM_COL32_BLACK, 0.3F) : kTrack);
                    Box(x0, y, w * std::clamp(row.fraction, 0.0F, 1.0F), 2, color);
                    continue;
                }
                const bool toggle = row.kind == view::Setting::Kind::Toggle;
                const int steps = toggle ? 2 : static_cast<int>(row.options.size());
                std::string shown = toggle ? (row.value ? page.onLabel : page.offLabel)
                                    : row.value >= 0 && row.value < steps ? row.options[static_cast<std::size_t>(row.value)] : std::string{};
                for (auto& c : shown)
                    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
                Text(valueX, box.y + (box.height - value * emBold) / 2, value, shown, color, kit::Align::Center, true, valueW - 30);
                int change = selected ? nav.dx : 0;
                if (row.kind == view::Setting::Kind::Stepper) {
                    const float cy = box.y + box.height / 2, half = TextWidth(value, shown, true) / 2 + 12;
                    if (row.value > 0)
                        list->AddTriangleFilled(At(valueX - half, cy), At(valueX - half + 5, cy - 4.5F), At(valueX - half + 5, cy + 4.5F), color);
                    if (row.value < steps - 1)
                        list->AddTriangleFilled(At(valueX + half, cy), At(valueX + half - 5, cy - 4.5F), At(valueX + half - 5, cy + 4.5F), color);
                    if (Click({valueX - half - 8, box.y, 18, box.height})) change = -1;
                    if (Click({valueX + half - 10, box.y, 18, box.height})) change = 1;
                }
                int updated = layout::StepValue(row.value, change, steps);
                if (toggle && ((selected && nav.accept) || Click(box))) updated = row.value ? 0 : 1;
                if (!row.disabled && updated != row.value) { result.changed = i; result.value = updated; }
            }
            if (!page.prompt.empty()) {
                // The question on a message-box plate across the middle of the rows; the hints answer it.
                const Rect plate{options.x, options.y + options.height / 2 - 24, options.width, 48};
                Box(plate.x, plate.y, plate.width, plate.height, IM_COL32(0x2B, 0x31, 0x3D, 245));
                Text(plate.x + plate.width / 2, plate.y + (48 - label * emBody) / 2, label, page.prompt, ink, kit::Align::Center, false, plate.width - 20);
            }
            result.back = nav.cancel;
            result.hint = Hints(page.hints, 667 - 14.5F, ink, true, Width() / 2);
            if (result.hint >= 0 && page.hints[static_cast<std::size_t>(result.hint)].padButton == FUSIONUI_PAD_B) result.back = true;
            return result;
        }
    }

    view::SettingsResult DrawSettings(const view::SettingsPage& page, const fo4::Nav& nav) {
        if (CurrentFamily() == Family::Fallout4) return Fo4Page(page, nav);
        if (CurrentFamily() == Family::Starfield) return StarfieldPage(page, nav);
        Anchor(Edge::Left);
        ShadowScope soft(TextShadow::Soft);
        const auto family = CurrentFamily();
        const auto ink = fo76::theme::MenuInk();
        const bool skyrim = family == Family::Skyrim, classic = Classic();
        // FO3 / FNV: the categories take the title list's right-hand column (StartMenu's settings_container) and the options
        // stand just left of them, nine rows on a soft dark strip (options_container over fuzzy.dds).
        const auto column = core::menus::ClassicColumn(static_cast<int>(page.categories.size()), Width());
        const float catX = classic ? column.x : skyrim ? 167.1F : 120;
        const float catTop = classic ? column.top : skyrim ? 159.3F : 200;
        const float catW = classic ? column.width : 220.0F;
        const float catPitch = classic ? column.pitch : 40;
        const Rect options = classic ? Rect{catX - 460, (720 - 9 * column.pitch) / 2, 440, 9 * column.pitch} :
                             skyrim ? Rect{442.1F, 179.3F, 700, 440} : Rect{471.4F, 347.8F, 550, 280};
        const float pitch = classic ? column.pitch : skyrim ? 40.0F : 29.05F;
        const float font = classic ? 19.0F : skyrim ? 22.0F : 19.0F;
        const int catVisible = page.category < 0 ? 0 : std::max(1, static_cast<int>((640 - catTop) / catPitch));
        const int catFirst = std::clamp(page.category - catVisible + 1, 0, std::max(0, static_cast<int>(page.categories.size()) - catVisible));
        if (classic) frames::SoftBacking(options.x - 20, 0, options.width + 40, 720, 40, modern::theme::Backdrop(IM_COL32(13, 13, 13, 160)));
        if (page.category < 0) {
            // A save's details: one fixed-height box, the screenshot over its lines.
            const Rect box{options.x - 330, options.y, 310, 300};
            frames::Panel(box.x, box.y, box.width, box.height, ink);
            const float pw = box.width - 16, ph = pw * 9 / 16;
            if (page.preview && page.previewWidth > 0 && page.previewHeight > 0) {
                const float scale = std::min(pw / page.previewWidth, ph / page.previewHeight);
                const float w = page.previewWidth * scale, h = page.previewHeight * scale;
                const float px = box.x + 8 + (pw - w) / 2, py = box.y + 8 + (ph - h) / 2;
                kit::Canvas()->AddImage(page.preview, At(px, py), At(px + w, py + h));
            }
            float y = box.y + 16 + ph;
            for (const auto& line : page.categories) {
                if (y + font > box.y + box.height - 6) break;
                Text(box.x + 12, y, font, line, ink, kit::Align::Left, false, box.width - 24);
                y += font + 5;
            }
        }
        for (int i = catFirst; i < static_cast<int>(page.categories.size()) && i < catFirst + catVisible; ++i) {
            const auto& label = page.categories[static_cast<std::size_t>(i)];
            // FO3 / FNV: boxed around the label like the title rows, on the same right edge.
            const float fitted = std::min(catW, TextWidth(font, label, false) + 24), rowY = catTop + (i - catFirst) * catPitch;
            const Rect row = classic ? Rect{catX + catW - fitted, rowY, fitted, catPitch} : Rect{catX, rowY, catW, 38};
            if (i == page.category) Mark(row, ink);
            const float y = classic ? row.y + (row.height - font) / 2 - 1 : row.y + 5;
            Text(row.x + row.width - (classic ? 12.0F : 10.0F), y, skyrim && i == page.category ? 27.0F : font, label,
                 family == Family::Fallout4 && i == page.category ? IM_COL32_BLACK
                 : CurrentFamily() == Family::Fallout76 ? (i == page.category ? fo76::theme::DarkOnGold : ink)  // FO76: full cream, dark on its plate
                                               : Fade(ink, i == page.category ? 1.0F : 0.6F), kit::Align::Right, !classic, row.width - 20);
        }
        std::vector<bool> disabled;
        for (const auto& row : page.rows) disabled.push_back(row.disabled);
        const int count = static_cast<int>(page.rows.size()), visible = std::max(1, static_cast<int>(options.height / pitch));
        view::SettingsResult result{layout::StepSelection(page.selected, nav.dy, disabled), page.scroll};
        if (Hover(options) && ImGui::GetIO().MouseWheel) result.selected = layout::StepSelection(result.selected, ImGui::GetIO().MouseWheel > 0 ? -1 : 1, disabled);
        result.scroll = layout::ScrollFor(result.selected, page.scroll, count, visible);
        kit::Canvas()->PushClipRect(At(options.x, options.y), At(options.x + options.width, options.y + options.height), true);
        for (int i = result.scroll; i < count && i < result.scroll + visible; ++i) {
            const auto& row = page.rows[static_cast<std::size_t>(i)];
            const Rect box{options.x, options.y + (i - result.scroll) * pitch, options.width, pitch - 1};
            const auto delta = ImGui::GetIO().MouseDelta;
            if (!row.disabled && Hover(box) && (delta.x || delta.y)) result.selected = i;
            if (!row.disabled && row.kind == view::Setting::Kind::Info && Click(box)) result.pressed = i;
            const bool selected = i == result.selected;
            if (selected) Mark(box, Fade(ink, row.disabled ? 0.3F : 1.0F));
            const auto color = Fade(family == Family::Fallout4 && selected ? IM_COL32_BLACK
                                    : CurrentFamily() == Family::Fallout76 && selected ? fo76::theme::DarkOnGold
                                                                              : ink,
                                    row.disabled ? 0.3F : 1.0F);
            Text(box.x + 10, box.y + 4, font, row.label, color, kit::Align::Left, false, box.width * 0.57F - 20);
            const float valueX = box.x + box.width * 0.79F, valueW = box.width * 0.35F;
            if (row.kind == view::Setting::Kind::Slider) {
                frames::Bar(valueX - valueW / 2, box.y + pitch / 2 - 2, valueW, 4, row.fraction, color);
                continue;
            }
            const bool toggle = row.kind == view::Setting::Kind::Toggle;
            const auto value = toggle ? std::string_view(row.value ? page.onLabel : page.offLabel) :
                row.value >= 0 && row.value < static_cast<int>(row.options.size()) ? std::string_view(row.options[static_cast<std::size_t>(row.value)]) : std::string_view{};
            Text(valueX, box.y + 4, font, value, color, kit::Align::Center, true, valueW - 30);
            int change = selected ? nav.dx : 0;
            if (row.kind == view::Setting::Kind::Stepper) {
                Text(valueX - valueW / 2, box.y + 3, font, "<", color);
                Text(valueX + valueW / 2, box.y + 3, font, ">", color, kit::Align::Right);
                if (Click({valueX - valueW / 2 - 5, box.y, 25, box.height})) change = -1;
                if (Click({valueX + valueW / 2 - 20, box.y, 25, box.height})) change = 1;
            }
            int updated = layout::StepValue(row.value, change, toggle ? 2 : static_cast<int>(row.options.size()));
            if (toggle && ((selected && nav.accept) || Click(box))) updated = row.value ? 0 : 1;
            if (!row.disabled && updated != row.value) { result.changed = i; result.value = updated; }
        }
        kit::Canvas()->PopClipRect();
        if (!page.prompt.empty()) {
            // The question sits on a plate across the middle of the list; the game's hint bar answers it.
            const Rect plate{options.x, options.y + options.height / 2 - 24, options.width, 48};
            Box(plate.x, plate.y, plate.width, plate.height, modern::theme::Backdrop(IM_COL32(0, 0, 0, 225)));
            kit::Canvas()->AddRect(At(plate.x, plate.y), At(plate.x + plate.width, plate.y + plate.height), ink, 0, 0, Px(1));
            Text(plate.x + plate.width / 2, plate.y + 12, font + 3, page.prompt, ink, kit::Align::Center, true, plate.width - 20);
        }
        result.back = nav.cancel;
        // FO3 / FNV: right-justified at the bottom right, as StartMenu's back and defaults buttons are.
        result.hint = classic ? Hints(page.hints, 667, ink, true, Width() - 40, fo4::Align::Right) : Hints(page.hints, 667, ink, true, Width() / 2);
        if (result.hint >= 0 && page.hints[static_cast<std::size_t>(result.hint)].padButton == FUSIONUI_PAD_B) result.back = true;
        return result;
    }

    void DrawLoading(const view::Loading& loading) {
        const auto display = ImGui::GetIO().DisplaySize;
        const auto family = CurrentFamily();
        const bool starfield = family == Family::Starfield;
        const auto fit = loading.image && !loading.minimal && !loading.spinnerOnly ?
            (starfield ? core::menus::PhotoFit(display.x, display.y, loading.imageWidth, loading.imageHeight) : layout::CoverRect(display.x, display.y, loading.imageWidth, loading.imageHeight)) : std::nullopt;
        if (loading.minimal || (starfield && fit))
            kit::Canvas()->AddRectFilled({0, 0}, display, IM_COL32_BLACK);
        if (fit) kit::Canvas()->AddImage(loading.image, {fit->x, fit->y}, {fit->x + loading.imageWidth * fit->scale, fit->y + loading.imageHeight * fit->scale});
        Anchor(Edge::Left);
        if (loading.minimal) return;
        ShadowScope soft(TextShadow::Soft);
        const auto ink = fo76::theme::MenuInk();
        if (!loading.spinnerOnly) {
            if (starfield) {
                kit::Canvas()->AddRectFilledMultiColor(At(0, 533), At(Width(), 720), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 225), IM_COL32(0, 0, 0, 225));
                // loadingmenu.swf: every field $NB_Grotesk_Semibold, the Starfield body face.
                Paragraph(99.25F / 1.5F, 931.7F / 1.5F, 28.0F / 1.5F, 1312.95F / 1.5F, 108.75F / 1.5F, loading.tip, ink, false);
                Text(193.3F / 1.5F, 871.6F / 1.5F, 16, loading.level, ink, kit::Align::Left, false, 600);
                Text(Width() - 85, 638, 14, loading.loadingLabel, ink, kit::Align::Right, false, 200);
            } else if (family == Family::Skyrim) {
                Paragraph(Width() - 48, 475, 22, 500, 180, loading.tip, ink, false, kit::Align::Right);
                Text(Width() - 48, 52, 24, loading.level, ink, kit::Align::Right, true, 350);
                Text(Width() - 90, 669, 16, loading.loadingLabel, ink, kit::Align::Right, false, 300);
            } else if (family == Family::Fallout4) {
                const float height = std::min(160.0F, WrappedHeight(19, 505, loading.tip, true));
                const float top = 704 - height;
                Paragraph(152, top, 19, 505, 160, loading.tip, ink, true);
                Text(141, top - 29, 17, loading.loadingLabel, ink, kit::Align::Left, false, 505);
                Text(141, top - 73, 19, loading.level, ink, kit::Align::Left, true, 505);
            } else {
                frames::Panel(48, 535, Width() - 96, 160, ink);
                Paragraph(70, 575, 19, Width() - 200, 100, loading.tip, ink, false);
                Text(70, 548, 18, loading.level, ink, kit::Align::Left, false, 400);
                Text(Width() - 90, 548, 18, loading.loadingLabel, ink, kit::Align::Right, false, 400);
            }
        }
        Spinner(Width() - (starfield ? 53.5F : 52), starfield ? 645.5F : 677, Classic() ? 18.0F : 13.0F, loading.seconds, ink);
    }

    void DrawDeath(const screens::death::Model& model, float alpha) {
        Anchor(Edge::Center);
        const auto ink = Fade(fo76::theme::Hud(model.ink), alpha), title = Fade(fo76::theme::Hud(model.titleColor), alpha);
        const bool ready = model.seconds <= 0;
        const bool skyrim = CurrentFamily() == Family::Skyrim;
        const float top = skyrim ? 420.0F : 535.0F, width = skyrim ? 410.0F : 420.0F;
        if (CurrentFamily() != Family::Fallout4) frames::Panel((1280 - width) / 2, top, width, ready ? 70.0F : 150.0F, ink);
        if (ready) {
            const fo4::Hint hint{FUSIONUI_PAD_A, "Space", model.hint.c_str()};
            Hints({&hint, 1}, top + 22, ink, false);
        } else {
            Text(640, top + 14, 28, model.title, title, kit::Align::Center, true, width - 30);
            Text(640, top + 63, 48, core::death::CountdownText(model.seconds), ink, kit::Align::Center);
        }
    }
}
