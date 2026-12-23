#include "styles/ConditionLabel.h"
#include "styles/common/NumberedCondition.h"
#include "styles/WheelCondition.h"
#include "styles/common/Menus.h"
#include "fusionui/UiColors.h"
#include "styles/Controls.h"
#include "styles/Frames.h"
#include "core/MenuStyles.h"
#include "core/MenuTimings.h"
#include "fusionui/fo76/Theme.h"
#include "kit/Localization.h"
#include <format>

namespace fusionui::styles::menus {
    namespace {
        using namespace hudDraw;
        namespace wheel = screens::wheel;
        namespace rules = core::wheel;
        using modern::theme::Family;

        // `inverted`: the art sits on a solid highlight and keeps the ink over its category colour.
        void Silhouette(const wheel::Slot& slot, float x, float y, float size, ImU32 ink, bool inverted = false) {
            if (!inverted) ink = IconInk(slot.tint, ink);
            if (slot.runs.empty()) return Icon(slot.icon, x, y, size, ink);
            int left = INT_MAX, top = INT_MAX, right = INT_MIN, bottom = INT_MIN;
            for (const auto& run : slot.runs) { left = std::min(left, run.x); top = std::min(top, run.y); right = std::max(right, run.x + run.length); bottom = std::max(bottom, run.y + 1); }
            const float unit = size / static_cast<float>(std::max(1, std::max(right - left, bottom - top)));
            for (const auto& run : slot.runs)
                Box(x - static_cast<float>(right - left) * unit / 2 + static_cast<float>(run.x - left) * unit,
                    y - static_cast<float>(bottom - top) * unit / 2 + static_cast<float>(run.y - top) * unit,
                    static_cast<float>(run.length) * unit, unit, Fade(ink, static_cast<float>(run.alpha) / 255));
        }

        void Condition(float x, float y, float width, float condition, float threshold, ImU32 ink) {
            if (NumberedCondition(x, y, width, condition, ink, threshold)) return;
            if (threshold <= 0 || condition > 1) {
                frames::Bar(x, y, width, 3, std::min(condition, 1.0F), Fade(ink, condition > 1 ? 0.35F : 1.0F));
                if (condition > 1) frames::Bar(x, y, width, 3, condition - 1, ink);
                return;
            }
            Box(x, y - 1, width, 5, Fade(ink, .15F));
            styles::ConditionFill(kit::Canvas(), At(x, y - 1), At(x + width, y + 4), condition, threshold, ink, Fade(ink, .4F));
        }

        void Condition(float x, float y, float width, const wheel::Slot& slot, ImU32 ink) {
            Condition(x, y, width, slot.condition, wheel::Threshold(slot), ink);
        }

        // x, y: its top left.
        void HandMark(float x, float y, float size, ImU32 ink) {
            kit::Canvas()->AddRect(At(x, y), At(x + size, y + size), ink, 0, 0, Px(size * 0.12F));
            const ImVec2 l[] = {At(x + size * 0.36F, y + size * 0.2F), At(x + size * 0.36F, y + size * 0.78F), At(x + size * 0.74F, y + size * 0.78F)};
            kit::Canvas()->AddPolyline(l, 3, ink, ImDrawFlags_None, Px(size * 0.16F));
        }

        void Info(const wheel::Slot& slot, float center, float top, ImU32 ink, float width) {
            if (slot.name.empty()) return;
            const std::string name = wheel::Title(slot);
            float y = Wrapped(center, top, 24, width, name, ink, true, kit::Align::Center);
            if (slot.leftHand) { HandMark(center - 8, y + 2, 16, ink); y += 24; }
            else if (slot.equipped) { Icon("item.equipped", center - 12, y + 10, 16, ink); y += 24; }
            if (!slot.ammo.empty()) { Text(center, y, 16, std::format("{} ({})", slot.ammo, slot.ammoCount), ink, kit::Align::Center); y += 25; }
            if (slot.condition >= 0) { Text(center - 105, y, 13, fusionui::styles::ConditionLabel(), ink, kit::Align::Right, false); Condition(center - 90, y + 8, 190, slot, ink); }
        }

        std::vector<fo4::Hint> HintsFor(const wheel::Model& model, bool gamepad, std::vector<std::string>& labels) {
            const auto facts = screens::wheel::FactsOf(model);
            const int selected = model.state.selected;
            const bool repair = selected >= 0 && selected < rules::kSlots && model.slots[static_cast<std::size_t>(selected)].condition >= 0;
            std::vector<fo4::Hint> hints;
            labels.reserve(16);
            const auto add = [&](std::uint32_t button, const char* key, std::string_view label) {
                labels.push_back(localization::Text(label));
                hints.push_back({button, key, labels.back().c_str()});
            };
            for (auto hint : rules::Hints(model.state, facts, gamepad, repair, static_cast<int>(model.wheels.size()))) {
                switch (hint) {
                case rules::Hint::Tent: add(FUSIONUI_PAD_Y, "T", "Survival Tent"); break;
                case rules::Hint::Scroll: add(common::kNoPad, "Mouse wheel", "Scroll"); break;
                case rules::Hint::Select: add(static_cast<std::uint32_t>(model.state.listOpen ? FUSIONUI_PAD_A : FUSIONUI_PAD_RS), model.state.listOpen ? "Space" : "Arrows", "Select"); break;
                case rules::Hint::Use: if (!model.state.listOpen) add(FUSIONUI_PAD_A, "Space", "Use"); break;
                case rules::Hint::Change: add(static_cast<std::uint32_t>(model.wheels.size() > 1 ? FUSIONUI_PAD_X : FUSIONUI_PAD_RB), "C", "Change"); break;
                case rules::Hint::Inspect: add(FUSIONUI_PAD_RS, "X", "Inspect"); break;
                case rules::Hint::InspectRepair: add(FUSIONUI_PAD_RS, "X", "Inspect/Repair"); break;
                case rules::Hint::Back: add(FUSIONUI_PAD_B, "Tab", "Back"); break;
                case rules::Hint::Wheel: add(FUSIONUI_PAD_LB, "Mouse wheel", "Wheel"); break;
                case rules::Hint::Rename: add(common::kNoPad, "R", model.renaming ? "Done" : "Rename"); break;
                case rules::Hint::LeftHand: add(FUSIONUI_PAD_LS, "G", "Left Hand"); break;
                case rules::Hint::Unequip: add(FUSIONUI_PAD_A, "Space", "Unequip"); break;
                case rules::Hint::Remove: add(FUSIONUI_PAD_BACK, "Del", "Remove"); break;
                case rules::Hint::Category: add(FUSIONUI_PAD_LB, "Left/Right", "Category"); break;
                case rules::Hint::Sort: add(FUSIONUI_PAD_X, "F1", "Sort"); break;
                }
            }
            hints.insert(hints.end(), wheel::ExtraHints::current.begin(), wheel::ExtraHints::current.end());
            return hints;
        }

        // The ring on the 1280 x 720 stage.
        namespace radial {
            constexpr float kCx = 640, kCy = 330, kDisc = 86, kIn = 92, kOut = 158, kIconR = 125, kIcon = 34, kHotkey = 170;
            constexpr float kTabIn = 182, kTabOut = 210;

            ImVec2 Polar(float r, float a) { return At(kCx + r * std::cos(a), kCy + r * std::sin(a)); }

            void Disc(float r, ImU32 color) { kit::Canvas()->AddCircleFilled(At(kCx, kCy), Px(r), color, 96); }

            void Wedge(float theta, float r0, float r1, float half0, float half1, ImU32 color) {
                constexpr int kSteps = 12;
                auto* list = kit::Canvas();
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                list->PrimReserve(kSteps * 6, (kSteps + 1) * 2);
                const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                for (int k = 0; k <= kSteps; ++k) {
                    const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
                    list->PrimWriteVtx(Polar(r0, theta + t * half0), uv, color);
                    list->PrimWriteVtx(Polar(r1, theta + t * half1), uv, color);
                }
                for (int k = 0; k < kSteps; ++k) {
                    const auto i = static_cast<ImDrawIdx>(base + 2 * k);
                    for (const int j : {0, 1, 3, 0, 3, 2}) list->PrimWriteIdx(static_cast<ImDrawIdx>(i + j));
                }
            }

            void WedgeOutline(float theta, float r0, float r1, float half0, float half1, ImU32 color, float thickness) {
                constexpr int kSteps = 16;
                ImVec2 points[2 * (kSteps + 1)];
                for (int k = 0; k <= kSteps; ++k) {
                    const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
                    points[k] = Polar(r0, theta + t * half0);
                    points[2 * kSteps + 1 - k] = Polar(r1, theta + t * half1);
                }
                kit::Canvas()->AddPolyline(points, 2 * (kSteps + 1), color, ImDrawFlags_Closed, Px(thickness));
            }

            void Highlight(Family family, float theta, float r0, float r1, float half0, float half1, ImU32 color) {
                switch (family) {
                case Family::Fallout4:
                case Family::Starfield: Wedge(theta, r0, r1, half0, half1, color); break;
                case Family::Fallout3:
                case Family::NewVegas:
                    Wedge(theta, r0, r1, half0, half1, Fade(color, 40.0F / 255));
                    WedgeOutline(theta, r0, r1, half0, half1, color, 1);
                    break;
                case Family::Skyrim: {
                    constexpr int kSteps = 12;
                    ImVec2 arc[kSteps + 1];
                    for (int k = 0; k <= kSteps; ++k) arc[k] = Polar(r1 - 2, theta + (-1.0F + 2.0F * static_cast<float>(k) / kSteps) * half1);
                    kit::Canvas()->AddPolyline(arc, kSteps + 1, color, ImDrawFlags_None, Px(1.5F));
                    frames::Diamond(kCx + (r1 + 6) * std::cos(theta), kCy + (r1 + 6) * std::sin(theta), 3, color);
                    break;
                }
                default:
                    Wedge(theta, r0, r1, half0, half1, Fade(color, 0.15F));
                    WedgeOutline(theta, r0, r1, half0, half1, color, 2);
                }
            }

            // `pivot` in screen pixels.
            void Rotate(int from, ImVec2 pivot, float angle) {
                auto& vertices = kit::Canvas()->VtxBuffer;
                const float c = std::cos(angle), s = std::sin(angle);
                for (int i = from; i < vertices.Size; ++i) {
                    const ImVec2 d{vertices[i].pos.x - pivot.x, vertices[i].pos.y - pivot.y};
                    vertices[i].pos = {pivot.x + d.x * c - d.y * s, pivot.y + d.x * s + d.y * c};
                }
            }

            // Bold text along the circle of radius `r`, centred on `theta`, with each glyph upright to the arc. It runs
            // clockwise on the upper half and counter-clockwise on the lower, so both read left to right. Shrinks to `room`
            // (arc length).
            void ArcText(std::string_view text, float theta, float r, float size, float room, ImU32 color) {
                if (text.empty()) return;
                if (const float width = TextWidth(size, text, true); width > room) size = std::max(8.0F, size * room / width);
                const float width = TextWidth(size, text, true);
                const bool lower = std::sin(theta) > 0.01F;
                for (std::size_t at = 0; at < text.size();) {
                    std::size_t next = at + 1;
                    while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) ++next;
                    const auto glyph = text.substr(at, next - at);
                    const float centre = TextWidth(size, text.substr(0, at), true) + TextWidth(size, glyph, true) / 2 - width / 2;
                    const float a = theta + (lower ? -1.0F : 1.0F) * centre / r;
                    const float x = kCx + r * std::cos(a), y = kCy + r * std::sin(a);
                    const int from = kit::Canvas()->VtxBuffer.Size;
                    Text(x, y - size * 0.62F, size, glyph, color, kit::Align::Center, true);
                    Rotate(from, At(x, y), lower ? a - 1.5707963F : a + 1.5707963F);
                    at = next;
                }
            }
        }

        // Fallout 4's FavoritesMenu.swf: Menu_mc locked to the bottom-right safe rect at (1216, 684), scale 0.7485;
        // FavoritesCross at (-417, -480) in it, its twelve 57-unit FavoritesEntry clips on a 60-unit cross.
        namespace fo4cross {
            constexpr float kMenuX = 1216, kMenuY = 684, kScale = 0.7485F, kCrossX = -417, kCrossY = -480;
            using core::menus::kFo4CrossCells, core::menus::kFo4CrossEntry;

            ImVec2 ToStage(float x, float y) { return {kMenuX + kScale * x, kMenuY + kScale * y}; }
            ImVec2 CrossPoint(float x, float y) { return ToStage(kCrossX + x, kCrossY + y); }

            // FO4 menu text has no outline or shadow; (x, y) is the glyph box top in the 720-line stage.
            void Label(float x, float y, float size, std::string_view text, ImU32 color, bool bold, kit::Align align, float fit) {
                if (const float width = TextWidth(size, text, bold, 0); fit > 0 && width > fit) size *= fit / width;
                const float s = Scale();
                kit::Text(x * s, y * s, size * s, text, color, bold, 0, align);
            }

            void Arrows(ImU32 ink) {
                // Shape 121: four arrows round the empty centre cell.
                const auto tri = [&](ImVec2 a, ImVec2 b, ImVec2 c) {
                    const auto p = [](ImVec2 v) { const auto s = CrossPoint(v.x, v.y); return At(s.x, s.y); };
                    kit::Canvas()->AddTriangleFilled(p(a), p(b), p(c), ink);
                };
                const auto stem = [&](float x0, float y0, float x1, float y1) {
                    const auto a = CrossPoint(x0, y0), b = CrossPoint(x1, y1);
                    Box(a.x, a.y, b.x - a.x, b.y - a.y, ink);
                };
                tri({205.55F, 193.55F}, {209.0F, 185.5F}, {212.45F, 193.55F}); stem(208.3F, 193.55F, 209.7F, 198.5F);
                tri({205.55F, 223.05F}, {209.0F, 230.6F}, {212.45F, 223.05F}); stem(208.3F, 218.1F, 209.7F, 223.05F);
                tri({193.75F, 204.6F}, {185.7F, 208.05F}, {193.75F, 211.5F}); stem(193.75F, 207.35F, 198.7F, 208.75F);
                tri({223.25F, 204.6F}, {231.3F, 208.05F}, {223.25F, 211.5F}); stem(218.3F, 207.35F, 223.25F, 208.75F);
            }

            void Draw(const wheel::Model& model, ImU32 ink, float alpha) {
                Anchor(Edge::Right);
                const bool keyboard = common::ActiveDevice() != FUSIONUI_DEVICE_GAMEPAD;
                const auto occupied = wheel::FactsOf(model).occupied;
                const int selected = core::menus::Fo4CrossClamp(occupied, model.state.selected);
                for (int i = 0; i < rules::kSlots; ++i) {
                    if (core::menus::Fo4CrossHidden(occupied, i)) continue;
                    const auto& slot = model.slots[static_cast<std::size_t>(i)];
                    const auto [ex, ey] = kFo4CrossCells[static_cast<std::size_t>(i)];
                    const auto origin = CrossPoint(ex, ey), center = CrossPoint(ex + 28.25F, ey + 27.5F);
                    const float size = kFo4CrossEntry * kScale;
                    if (controls::Hover({origin.x, origin.y, size, size})) WheelHit().slot = i;
                    // bUseShadedBackground: the engine darkens the entry's bounds.
                    Box(origin.x, origin.y, size, size, modern::theme::SchemeFill(core::framebacking::Fo4Shade(Fade(ink, alpha))));
                    if (!slot.name.empty()) Silhouette(slot, center.x, center.y, 32 * kScale, ink);  // HotkeyIcons_6 art spans ~31 of 54
                    // Quickkey_tf ($MAIN_Font 20 at (2, 0)) shows for keyboard and mouse only.
                    if (keyboard) Label(origin.x + 4 * kScale, origin.y + 2 * kScale, 20 * kScale, rules::HotkeyLabel(i), ink, false, kit::Align::Left, 0);
                }
                // Selection_mc (shape 123): a 3-unit hollow square over the selected entry.
                if (selected >= 0 && selected < rules::kSlots) {
                    const auto [ex, ey] = kFo4CrossCells[static_cast<std::size_t>(selected)];
                    const auto a = CrossPoint(ex + 0.5F, ey + 0.75F), b = CrossPoint(ex + 56.5F, ey + 56.75F);
                    kit::Canvas()->AddRect(At(a.x, a.y), At(b.x, b.y), ink, 0, 0, Px(3 * kScale));
                }
                Arrows(ink);
                // ItemName_tf ($MAIN_Font_Bold 28, 400 wide) and ItemAmmo_tf ($MAIN_Font 24, 300 wide), centred over the cross.
                if (selected < 0 || selected >= rules::kSlots) return;
                const auto& slot = model.slots[static_cast<std::size_t>(selected)];
                if (slot.name.empty()) return;
                const auto name = wheel::Title(slot);
                const auto nameAt = ToStage(-406.5F + 198, -557);
                Label(nameAt.x, nameAt.y, 28 * kScale, name, ink, true, kit::Align::Center, 396 * kScale);
                if (!slot.ammo.empty()) {
                    const auto ammoAt = ToStage(-356.5F + 148, -519.4F);
                    Label(ammoAt.x, ammoAt.y, 24 * kScale, std::format("{} ({})", slot.ammo, slot.ammoCount), ink, false, kit::Align::Center, 296 * kScale);
                }
            }
        }
    }

    void DrawWheel(const wheel::Model& model, float alpha) {
        Anchor(Edge::Center);
        const auto family = modern::theme::CurrentAppearance().family;
        // Drawn on the HUD layer, which BeginMenu's one text shadow per style does not reach.
        const ShadowScope menuShadow(family == Family::Fallout4 ? TextShadow::None : TextShadow::Style);
        const bool skyrim = family == Family::Skyrim, list = wheel::UsesList(family), starfield = family == Family::Starfield;
        const float open = skyrim ? core::menus::MenuFrame(core::menus::SkyrimFavoritesOpen, model.state.openAge) / 256.0F : 1;
        const auto ink = Fade(fo76::theme::Hud(model.palette.ink), alpha * open), accent = Fade(fo76::theme::Hud(model.palette.accent), alpha * open);
        const float dim = model.state.listOpen ? 0.4F : 1;
        const auto slotInk = Fade(ink, dim), slotAccent = Fade(accent, dim);
        const int selected = model.state.selected;
        if (list) {
            const float slide = skyrim ? core::menus::MenuFrame(core::menus::SkyrimFavoritesSlide, model.state.openAge) : 0;
            const bool scrolls = skyrim && !model.pointer;
            const float x = (skyrim ? 430.0F : 72.0F) + slide, top = scrolls ? 454.0F : skyrim ? 270.0F : 300.0F, width = skyrim ? 340.0F : 420.0F;
            frames::Panel(x - 15, top - 38, width + 30, scrolls ? 245.0F : skyrim ? 391.0F : 360.0F, slotInk);
            const auto tab = model.tab == "FAVORITES" ? localization::Text("Favorites") : localization::Text(model.tab);
            Text(x + width, top - 31, 20, tab, slotAccent, kit::Align::Right, true, width);
            const int first = scrolls ? std::max(0, selected) - 3 : 0, visible = scrolls ? 7 : 12;
            float y = top;
            for (int row = 0; row < visible; ++row) {
                const int index = first + row;
                const bool active = index == selected;
                const float height = skyrim ? active ? 35.0F : 28.0F : 26.0F;
                if (index >= 0 && index < rules::kSlots) {
                    const auto& slot = model.slots[static_cast<std::size_t>(index)];
                    const auto color = Fade(active ? slotAccent : slotInk, active ? 1.0F : 0.6F);
                    if (controls::Hover({x, y, width, height})) WheelHit().slot = index;
                    if (active) {
                        Line(x, y + height - 1, x + width, y + height - 1, color);
                        if (skyrim) frames::Diamond(x + width + 8, y + height / 2, 4, color);
                        else kit::Canvas()->AddRect(At(x, y), At(x + width, y + height), color, 0, 0, Px(1));
                    }
                    Text(x + 7, TextTop(y, height, 15, false), 15, rules::HotkeyLabel(index), color, kit::Align::Left, false);
                    if (slot.equipped) Icon("item.equipped", x + 36, y + height / 2, 13, color);
                    const auto name = slot.name.empty() ? std::string("—") : wheel::Title(slot);
                    // The Pip-Boy 3000's item lists are left aligned after the equipped mark; Skyrim's favorites hug the right.
                    if (skyrim) Text(x + width - 9, TextTop(y, height, 18, active), 18, name, color, kit::Align::Right, active, width - 65, 1);
                    else Text(x + 52, TextTop(y, height, 19, active), 19, name, color, kit::Align::Left, active, width - 61);
                }
                y += height;
            }
            if (selected >= 0 && selected < rules::kSlots && !model.state.listOpen) {
                const auto& slot = model.slots[static_cast<std::size_t>(selected)];
                Silhouette(slot, 1000, 405, 90, ink);
                Info(slot, 1000, 475, ink, 360);
            }
        } else if (starfield) {
            for (int i = 0; i < rules::kSlots; ++i) {
                const auto& slot = model.slots[static_cast<std::size_t>(i)];
                const bool active = i == selected;
                const float phase = core::menus::MenuFrame(core::menus::StarfieldFavoritesOpen[static_cast<std::size_t>(i)], model.state.openAge) / 256.0F;
                const auto color = Fade(active ? slotAccent : slotInk, phase * (active ? 1.0F : 0.6F));
                const auto [cx, cy] = core::menus::kStarfieldCrossCenters[static_cast<std::size_t>(i)];
                const float x = 640 + cx / 1.5F, y = 360 + cy / 1.5F;
                if (controls::Hover({x - 26, y - 26, 52, 52})) WheelHit().slot = i;
                Box(x - 26, y - 26, 52, 52, Fade(modern::theme::Backdrop(IM_COL32(16, 27, 39, 220)), alpha * dim * phase));
                if (active) { Box(x - 26, y - 26, 2, 52, color); kit::Canvas()->AddRect(At(x - 26, y - 26), At(x + 26, y + 26), color, 0, 0, Px(1)); }
                if (!slot.name.empty()) Silhouette(slot, x, y - 2, 30.0F, color);
                Text(x - 21, y - 25, 11, rules::HotkeyLabel(i), color, kit::Align::Left, false);
                if (slot.count > 1) Text(x + 21, y + 10, 11, std::to_string(slot.count), color, kit::Align::Right, false);
                if (slot.leftHand) HandMark(x + 12, y - 22, 12, color);
                else if (slot.equipped) Icon("item.equipped", x + 18, y - 16, 10, color);
                if (slot.condition >= 0) Condition(x - 21, y + 22, 42, slot, color);
            }
            const auto tab = model.tab == "FAVORITES" ? localization::Text("Favorites") : localization::Text(model.tab);
            Text(640, 85.0F, 20, tab, slotAccent, kit::Align::Center, true, 330);
            if (selected >= 0 && selected < rules::kSlots) Info(model.slots[static_cast<std::size_t>(selected)], 1040.0F, 290.0F, slotInk, 360.0F);
        } else {
            fo4cross::Draw(model, slotInk, alpha * dim);
            Anchor(Edge::Center);
        }
        // Fallout 4's cross sits bottom right, so its quick inventory opens on the left.
        if (model.state.listOpen) QuickInventory(model, list ? 850.0F : starfield ? 915.0F : 90.0F, list ? 360.0F : 330.0F, ink, accent);
        std::vector<std::string> hintLabels;
        const auto hints = HintsFor(model, common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD, hintLabels);
        controls::ScreenHints(hints, ink, false);
    }

    void QuickInventory(const wheel::Model& model, float x, float width, ImU32 ink, ImU32 accent) {
        const float bottom = 635, header = 160, top = header + 60;
        frames::Panel(x, header - 38, width, bottom - header + 38, ink);
        Text(x + width / 2, header - 29, 20, localization::Text(model.listTitle), accent, kit::Align::Center, true, width - 20);
        Text(x + 15, header, 16, std::format("< {} >", localization::Text(rules::CategoryLabel(model.state.category))), accent, kit::Align::Left, true, width / 2);
        Text(x + width - 15, header, 16, std::format("{}: {}", localization::Text("Sort"), localization::Text(rules::SortLabel(model.state.sort))), ink, kit::Align::Right, false, width / 2 - 20);
        kit::Canvas()->AddRect(At(x + 12, header + 26), At(x + width - 12, header + 52), Fade(ink, 0.6F), 0, 0, Px(1));
        if (model.state.search.empty()) Text(x + 20, header + 31, 15, localization::Text("Search"), Fade(ink, 0.45F), kit::Align::Left, false, width - 40);
        else Text(x + 20, header + 31, 15, model.state.search + "_", ink, kit::Align::Left, false, width - 40);
        const int count = static_cast<int>(model.rows.size()), visible = static_cast<int>((bottom - top) / 30);
        auto& list = QuickRows(model);
        list.SetVisibleRows(visible);
        list.SetCount(count);
        list.Select(model.state.listIndex);
        const int first = list.First();
        if (!count) Text(x + width / 2, top + 12, 18, localization::Text(model.noItems), ink, kit::Align::Center, false, width - 25);
        for (int i = first; i < count && i < first + visible; ++i) {
            const auto& row = model.rows[static_cast<std::size_t>(i)];
            const float y = top + (i - first) * 30;
            const bool active = i == model.state.listIndex;
            if (controls::Hover({x + 8, y, width - 16, 30})) WheelHit().row = i;
            if (active) { Box(x + 8, y, width - 16, 28, Fade(accent, 0.15F)); Line(x + 8, y + 28, x + width - 8, y + 28, accent); }
            float left = x + 15;
            if (row.equipped) { Icon("item.equipped", left + 5, y + 13, 12, ink); left += 20; }
            if (row.slot >= 0) { Icon("item.favorite", left + 5, y + 13, 12, ink); left += 20; }
            const auto name = row.text + (row.count > 1 ? std::format(" ({})", row.count) : "");
            Text(left, TextTop(y, 28, 16, active), 16, name, active ? accent : ink, kit::Align::Left, active, width - (left - x) - 20);
        }
    }

    void DrawRadial(const wheel::Model& model, float alpha) {
        using namespace radial;
        Anchor(Edge::Center);
        const auto family = modern::theme::CurrentAppearance().family;
        // Drawn on the HUD layer, which BeginMenu's one text shadow per style does not reach.
        const ShadowScope menuShadow(family == Family::Fallout4 ? TextShadow::None : TextShadow::Style);
        const auto ink = Fade(fo76::theme::Hud(model.palette.ink), alpha), accent = Fade(fo76::theme::Hud(model.palette.accent), alpha);
        const float dim = model.state.listOpen ? 0.4F : 1;
        const auto slotInk = Fade(ink, dim), slotAccent = Fade(accent, dim);
        const auto backdrop = Fade(modern::theme::Backdrop(IM_COL32(16, 22, 28, 215)), alpha * dim);
        const int selected = model.state.selected;
        const bool inverted = family == Family::Fallout4 || family == Family::Starfield;  // their highlight is solid, its text black
        constexpr float kHalf = 3.14159265F / rules::kSlots;
        const auto mouse = ImGui::GetMousePos(), middle = At(kCx, kCy);
        if (const float r = std::hypot(mouse.x - middle.x, mouse.y - middle.y); r >= Px(kIn) && r <= Px(kOut))
            WheelHit().slot = rules::Sector(mouse.x - middle.x, mouse.y - middle.y);
        Disc(kDisc, backdrop);
        for (int i = 0; i < rules::kSlots; ++i) {
            const auto& slot = model.slots[static_cast<std::size_t>(i)];
            const float theta = rules::SlotAngle(i);
            const bool active = i == selected;
            const float h0 = kHalf - 2.0F / kIn, h1 = kHalf - 2.0F / kOut;
            Wedge(theta, kIn, kOut, h0, h1, family == Family::Starfield ? Fade(slotInk, 0.2F) : backdrop);
            if (active) Highlight(family, theta, kIn, kOut, h0, h1, slotAccent);
            const float x = kCx + kIconR * std::cos(theta), y = kCy + kIconR * std::sin(theta);
            const auto color = active && inverted ? uicolors::OnHighlight(IM_COL32_BLACK) : Fade(active ? slotAccent : slotInk, active ? 1.0F : 0.8F);
            if (!slot.name.empty()) Silhouette(slot, x, y, kIcon, color, active && inverted);
            if (slot.leftHand) HandMark(x + 18, y - 30, 16, color);
            else if (slot.equipped) Icon("item.equipped", x + 16, y - 14, 10, color);
            Text(kCx + kHotkey * std::cos(theta), kCy + kHotkey * std::sin(theta) - 7, 12, rules::HotkeyLabel(i), slotInk, kit::Align::Center, false);
        }
        const int count = model.wheels.size() > 1 ? static_cast<int>(model.wheels.size()) : 0;
        for (int i = 0; i < count; ++i) {
            const float theta = rules::RingTabAngle(i, count), half = 3.14159265F / static_cast<float>(count);
            const float h0 = half - 3.0F / kTabIn, h1 = half - 3.0F / kTabOut;
            const bool shown = i == model.wheel, hovered = i == model.hoverTab;
            Wedge(theta, kTabIn, kTabOut, h0, h1, backdrop);
            if (shown || hovered) Highlight(family, theta, kTabIn, kTabOut, h0, h1, Fade(slotAccent, shown ? 1.0F : 0.5F));
            auto name = model.wheels[static_cast<std::size_t>(i)];
            if (shown && model.renaming) name += "_";
            const auto color = shown && inverted ? uicolors::OnHighlight(IM_COL32_BLACK) : shown || hovered ? slotAccent : Fade(slotInk, 0.8F);
            ArcText(name, theta, (kTabIn + kTabOut) / 2, 13, 2 * half * (kTabIn + kTabOut) / 2 - 16, color);
        }
        if (selected >= 0 && selected < rules::kSlots) {
            const auto& slot = model.slots[static_cast<std::size_t>(selected)];
            if (!slot.name.empty()) {
                Silhouette(slot, kCx, kCy - 14, 64, slotInk);
                if (slot.leftHand) HandMark(kCx + 44, kCy - 62, 22, slotInk);
                // A pair: the first item's bar above the art, the second's below it.
                const auto* lower = wheel::LowerOf(model, slot);
                if (slot.condition >= 0) Condition(kCx - 40, lower ? kCy - 66 : kCy + 34, 80, slot, slotInk);
                if (lower) Condition(kCx - 40, kCy + 34, 80, lower->condition, lower->threshold, slotInk);
                const std::string name = wheel::Title(slot);
                Text(kCx, kCy + kTabOut + 10, 22, name, slotAccent, kit::Align::Center, true, 520);
                if (!slot.ammo.empty())
                    Text(kCx, kCy + kTabOut + 38, 15, std::format("{} ({})", slot.ammo, slot.ammoCount), slotInk, kit::Align::Center, false);
            }
        }
        const auto tab = model.tab == "FAVORITES" ? localization::Text("Favorites") : localization::Text(model.tab);
        Text(kCx, 40, 20, tab, slotAccent, kit::Align::Center, true, 330);
        if (model.state.listOpen) QuickInventory(model, 880, 360, ink, accent);
        std::vector<std::string> hintLabels;
        const auto hints = HintsFor(model, common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD, hintLabels);
        controls::ScreenHints(hints, ink, false);
    }
}
