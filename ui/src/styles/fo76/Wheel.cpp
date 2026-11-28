#include "styles/fo76/Wheel.h"
#include "styles/fo76/ButtonHints.h"
#include "styles/fo76/Inventory.h"
#include "core/IconRuns.h"
#include "core/InventoryRows.h"
#include "fusionui/fo76/Theme.h"
#include "styles/fo76/HudDraw.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>

namespace fusionui::fo76::wheel {
    namespace {
        using namespace hud::draw;
        namespace cw = core::wheel;

        // radialmenu.swf, favorites mode, on its 1920 x 1080 stage.
        constexpr float kCx = 959.65F, kCy = 538.75F;            // wheel disk (shape 522) centre
        constexpr float kDiskR = 250.5F;                         // #242A2B at 80 % under a #182A40 radial gradient
        constexpr float kDiscX = 960.0F, kDiscY = 539.3F, kDiscR = 146.4F;  // Background_mc centre disc
        constexpr float kWedgeIn = 151.5F, kWedgeOut = 248.7F;   // Tier1Backer bitmap, entry 2 at 0 degrees
        constexpr float kHalfIn = 0.2478F, kHalfOut = 0.2566F;   // 14.2 / 14.7 degrees: straight sides
        constexpr float kOutline = 3.5F;                         // selection outline (shape 490)
        constexpr float kIconR = 199.5F, kIconBox = 50.0F;       // Icon_mc: the art measures ~50 across in the reference render
        constexpr float kHotkeyR = 276.4F, kHotkeyCap = 15.6F;   // Hotkey_tf: $MAIN_Font_Bold 22
        constexpr float kListDim = 177.0F / 256.0F;              // "radialInventory": wheel layers at 177 / 256
        constexpr ImU32 kBacker = IM_COL32(0x18, 0x1C, 0x1D, 0xFF), kGradient = IM_COL32(0x18, 0x2A, 0x40, 0xFF);
        constexpr ImU32 kHighlight = IM_COL32(0xF0, 0xC6, 0x58, 0xFF);

        ImU32 Alpha(ImU32 color, float alpha) { return Fade(color, alpha); }
        ImU32 Scale(ImU32 color, float k) {
            const auto ch = [&](int shift) { return static_cast<ImU32>(static_cast<float>((color >> shift) & 0xFF) * k + 0.5F) << shift; };
            return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | (color & IM_COL32_A_MASK);
        }
        ImVec2 Polar(float r, float a) { return fo4::Stage(kCx + r * std::cos(a), kCy + r * std::sin(a)); }

        // Annular sector with straight sides, as a quad strip; colours run from the inner to the outer arc.
        void Wedge(float theta, float r0, float r1, float half0, float half1, ImU32 inner, ImU32 outer) {
            constexpr int kSteps = 12;
            auto* list = fo4::Canvas();
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            list->PrimReserve(kSteps * 6, (kSteps + 1) * 2);
            const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            for (int k = 0; k <= kSteps; ++k) {
                const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
                list->PrimWriteVtx(Polar(r0, theta + t * half0), uv, inner);
                list->PrimWriteVtx(Polar(r1, theta + t * half1), uv, outer);
            }
            for (int k = 0; k < kSteps; ++k) {
                const auto i = static_cast<ImDrawIdx>(base + 2 * k);
                list->PrimWriteIdx(i);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 1));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 3));
                list->PrimWriteIdx(i);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 3));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(i + 2));
            }
        }

        void Outline(float theta, ImU32 color, float thickness = kOutline) {
            constexpr int kSteps = 16;
            const float r0 = kWedgeIn + thickness / 2, r1 = kWedgeOut - thickness / 2;
            const float h0 = kHalfIn - thickness / 2 / r0, h1 = kHalfOut - thickness / 2 / r1;
            ImVec2 points[2 * (kSteps + 1)];
            for (int k = 0; k <= kSteps; ++k) {
                const float t = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
                points[k] = Polar(r0, theta + t * h0);
                points[2 * kSteps + 1 - k] = Polar(r1, theta + t * h1);
            }
            fo4::Canvas()->AddPolyline(points, 2 * (kSteps + 1), color, ImDrawFlags_Closed, fo4::Px(thickness));
        }

        // Fan from the centre colour to the rim colour (Flash radial gradients).
        void RadialFill(float cx, float cy, float r, ImU32 center, ImU32 rim) {
            constexpr int kSteps = 96;
            auto* list = fo4::Canvas();
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            list->PrimReserve(kSteps * 3, kSteps + 1);
            const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
            list->PrimWriteVtx(fo4::Stage(cx, cy), uv, center);
            for (int k = 0; k < kSteps; ++k) {
                const float a = 6.2831853F * static_cast<float>(k) / kSteps;
                list->PrimWriteVtx(fo4::Stage(cx + r * std::cos(a), cy + r * std::sin(a)), uv, rim);
            }
            for (int k = 0; k < kSteps; ++k) {
                list->PrimWriteIdx(base);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + k));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (k + 1) % kSteps));
            }
        }

        // The left-hand weapon's mark, the Pip-Boy list's boxed L (FusionInventoryList.as DrawHand): x, y its top left.
        void HandMark(float x, float y, float size, ImU32 ink) {
            fo4::Canvas()->AddRect(fo4::Stage(x, y), fo4::Stage(x + size, y + size), ink, 0.0F, 0, fo4::Px(size * 0.12F));
            const ImVec2 l[] = {fo4::Stage(x + size * 0.36F, y + size * 0.2F), fo4::Stage(x + size * 0.36F, y + size * 0.78F),
                                fo4::Stage(x + size * 0.74F, y + size * 0.78F)};
            fo4::Canvas()->AddPolyline(l, 3, ink, ImDrawFlags_None, fo4::Px(size * 0.16F));
        }

        // The slot's art (silhouette, else its icon key) with radialCategoryIconContainer's gold glow.
        void ItemArt(const Slot& slot, float cx, float cy, float box, ImU32 tint, ImU32 glowColor, float glow, float alpha) {
            const auto art = [&](float dx, float dy, ImU32 color, float a) {
                if (!slot.runs.empty()) core::iconruns::DrawRuns(fo4::Canvas(), slot.runs, cx + dx, cy + dy, box, Fade(color, a), fo4::Stage);
                else Icon(slot.icon.empty() ? "item.type.misc" : slot.icon, cx + dx, cy + dy, box, color, a);
            };
            if (glow > 0.0F) {
                const DropShadow halo{glowColor, 0.0F, 0.0F, 4.0F, glow};
                const float px = fo4::Px(1.0F);
                ShadowLayers(halo, alpha, [&](ImVec2 offset, ImU32 color) {
                    art(offset.x / px, offset.y / px, color | IM_COL32_A_MASK, static_cast<float>(color >> IM_COL32_A_SHIFT) / 255.0F);
                });
            }
            art(0, 0, tint, alpha);
        }

        // FO76's "hot" ring roll-on (RadialMenuRingInner frames 1-6): entries 179 -> 256.
        float RingAlpha(float openAge) {
            static constexpr float kHot[] = {179, 194, 210, 225, 241, 256};
            const auto frame = std::min<std::size_t>(static_cast<std::size_t>(std::max(openAge, 0.0F) * 30.0F), 5);
            return kHot[frame] / 256.0F;
        }

        void Ring(const Model& m, const Palette& p, float alpha) {
            const bool keyboard = common::ActiveDevice() != FUSIONUI_DEVICE_GAMEPAD;
            for (int i = 0; i < cw::kSlots; ++i) {
                const float theta = cw::SlotAngle(i);
                const auto& slot = m.slots[static_cast<std::size_t>(i)];
                const bool selected = i == m.state.selected;
                const float age = m.state.ages[static_cast<std::size_t>(i)];
                if (slot.name.empty()) {
                    // Backer_mc frame 2: the 10 px black frame bitmap at 128 / 256 under the backer at 192 / 256.
                    Outline(theta, Alpha(IM_COL32(16, 16, 16, 255), 0.5F * alpha), 10.0F);
                    Wedge(theta, kWedgeIn, kWedgeOut, kHalfIn, kHalfOut, Alpha(kBacker, 0.75F * alpha), Alpha(kBacker, 0.75F * alpha));
                } else {
                    Wedge(theta, kWedgeIn, kWedgeOut, kHalfIn, kHalfOut, Alpha(kBacker, alpha), Alpha(kBacker, alpha));
                }
                if (const float h = cw::HighlightAlpha(selected, age) * alpha; h > 0.0F) {
                    // BackgroundHighlight_mc: the gold gradient bitmap at 84 / 256, then the outline.
                    constexpr float kFill = 84.0F / 256.0F;
                    Wedge(theta, kWedgeIn, kWedgeOut, kHalfIn, kHalfOut, Alpha(theme::Hud(kHighlight), 196.0F / 255.0F * kFill * h),
                          Alpha(theme::Hud(kHighlight), 68.0F / 255.0F * kFill * h));
                    Outline(theta, Alpha(p.accent, h));
                }
                const float ix = kCx + kIconR * std::cos(theta), iy = kCy + kIconR * std::sin(theta);
                if (!slot.name.empty()) {
                    const auto pose = cw::IconPoseAt(selected, age);
                    ItemArt(slot, ix, iy, kIconBox, Scale(slot.tint ? slot.tint : p.ink, pose.brightness), p.accent, pose.glow, alpha);
                    if (slot.leftHand) HandMark(ix + 22, iy - 36, 18, Alpha(p.ink, alpha));
                }
                // Hotkey_tf shows only for keyboard and mouse (showKeyLabels).
                if (!keyboard) continue;
                const float hx = kCx + kHotkeyR * std::cos(theta), hy = kCy + kHotkeyR * std::sin(theta);
                FilteredCaps(kShadow, hx, hy - kHotkeyCap / 2, kHotkeyCap, cw::HotkeyLabel(i), p.ink, alpha, true, Align::Center);
            }
        }

        // CenterInfo_mc: icon in the disc, CND meter under it, name and ammo below the wheel.
        void CenterInfo(const Model& m, const Palette& p, float alpha) {
            const int s = m.state.selected;
            if (s < 0 || s >= cw::kSlots || m.slots[static_cast<std::size_t>(s)].name.empty()) return;
            const auto& slot = m.slots[static_cast<std::size_t>(s)];
            // IconContainer_mc at clipScale 1.7: the art measures ~115 across in the reference render.
            ItemArt(slot, 959.8F, 540.9F, slot.runs.empty() ? 92.0F : 118.0F, slot.tint ? slot.tint : p.ink, p.accent, 0.0F, alpha);
            if (slot.leftHand) HandMark(1012.0F, 468.0F, 26.0F, Alpha(p.ink, alpha));
            if (slot.condition >= 0.0F) {
                // ConditionBar_mc at 0.61: dark backing, "CND", the meter frame and its fill.
                Box(885.9F, 625.6F, 1037.3F, 648.6F, Alpha(kBacker, 0.3F * alpha));
                FilteredCaps(kShadow, 892.4F, 633.5F, 9.5F, "CND", p.ink, alpha);
                Box(933.7F, 630.1F, 1031.3F, 644.7F, Alpha(kBacker, 0.35F * alpha));
                fo4::Canvas()->AddRect(fo4::Stage(933.7F, 630.1F), fo4::Stage(1031.3F, 644.7F), Alpha(p.ink, alpha), 0.0F, 0, fo4::Px(1.0F));
                const auto fill = core::inventory::ConditionBar(slot.condition);
                const float x0 = 935.7F, x1 = 1029.3F, w = x1 - x0;
                if (fill.dim > 0.0F) Box(x0, 632.1F, x0 + w * fill.dim - 1, 642.7F, Alpha(p.ink, 0.45F * alpha));
                if (fill.bright > 0.0F) Box(x0, 632.1F, x0 + w * fill.bright - 1, 642.7F, Alpha(p.ink, alpha));
            }
            const auto title = screens::wheel::Title(slot);
            // The bottom wheel tab's name sits where FO76 puts the item name, so several wheels push it down.
            const float drop = m.wheels.size() > 1 ? 60.0F : 0.0F;
            FilteredCaps(kShadow, 954.7F, 836.0F + drop, 32.7F, title, p.accent, alpha, true, Align::Center);
            if (!slot.ammo.empty())
                FilteredCaps(kShadow, 961.25F, 885.2F + drop, 18.5F, std::format("{} ({})", slot.ammo, slot.ammoCount), p.ink, alpha, true,
                             Align::Center);
        }

        // radialTab: the gold blade with its slanted end, width = label + its height + 70 (updateFillWidth).
        void Tab(const Model& m, const Palette& p, float alpha) {
            constexpr float kTop = 1016.6F, kBottom = 1056.1F, kCap = 18.5F;
            // The corner shade under the tab: black 0.85 at the bottom-left corner, clear at the other two points.
            {
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                auto* list = fo4::Canvas();
                list->PrimReserve(3, 3);
                const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                list->PrimWriteVtx(fo4::Stage(0.8F, 551.75F), uv, IM_COL32(0, 0, 0, 0));
                list->PrimWriteVtx(fo4::Stage(529.35F, 1080.25F), uv, IM_COL32(0, 0, 0, 0));
                list->PrimWriteVtx(fo4::Stage(0.9F, 1080.35F), uv, Alpha(IM_COL32(0, 0, 0, 255), 0.85F * alpha));
                list->PrimWriteIdx(base);
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1));
                list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 2));
            }
            const float width = fo4::TextWidth(26.0F, m.tab, true) + 31.0F + 70.0F;  // 31: the 26 pt field's textHeight
            const float slant = 54.7F * width / 215.2F;
            const ImVec2 blade[4] = {fo4::Stage(0.8F, kTop), fo4::Stage(0.8F + width, kTop), fo4::Stage(0.8F + width - slant, kBottom),
                                     fo4::Stage(0.8F, kBottom)};
            fo4::Canvas()->AddConvexPolyFilled(blade, 4, Alpha(p.accent, alpha));
            Caps(24.9F, 1028.4F, kCap, m.tab, Alpha(kBacker, alpha), true);
        }

        std::vector<ButtonHint> HintRow(const Model& m, const cw::Facts& facts) {
            const bool pad = common::ActiveDevice() == FUSIONUI_DEVICE_GAMEPAD;
            const int s = m.state.selected;
            const bool repairable = s >= 0 && s < cw::kSlots && m.slots[static_cast<std::size_t>(s)].condition >= 0.0F;
            std::vector<ButtonHint> row;
            for (const auto hint : cw::Hints(m.state, facts, pad, repairable, static_cast<int>(m.wheels.size()))) {
                switch (hint) {
                case cw::Hint::Tent: row.push_back({"T)", "Survival Tent", true, FUSIONUI_PAD_Y}); break;
                case cw::Hint::Scroll: row.push_back({"Mousewheel)", "Scroll"}); break;
                case cw::Hint::Select: row.push_back({"Space)", "Select", true, static_cast<std::uint32_t>(m.state.listOpen ? FUSIONUI_PAD_A : FUSIONUI_PAD_RS)}); break;
                case cw::Hint::Use: row.push_back({"Space)", "Use", true, FUSIONUI_PAD_A}); break;
                // With several wheels the bumpers change wheels, so Change moves to X.
                case cw::Hint::Change: row.push_back({"C)", "Change", true, static_cast<std::uint32_t>(m.wheels.size() > 1 ? FUSIONUI_PAD_X : FUSIONUI_PAD_RB)}); break;
                case cw::Hint::Inspect: row.push_back({"X)", "Inspect", true, FUSIONUI_PAD_RS}); break;
                case cw::Hint::InspectRepair: row.push_back({"X)", "Inspect/Repair", true, FUSIONUI_PAD_RS}); break;
                case cw::Hint::Back: row.push_back({"Tab)", "Back", true, FUSIONUI_PAD_B}); break;
                case cw::Hint::Wheel: row.push_back({"Mousewheel)", "Wheel", true, FUSIONUI_PAD_LB}); break;
                case cw::Hint::Rename: row.push_back({"R)", m.renaming ? "Done" : "Rename"}); break;
                case cw::Hint::Category: row.push_back({"Left/Right)", "Category", true, FUSIONUI_PAD_LB}); break;
                case cw::Hint::Sort: row.push_back({"F1)", "Sort", true, FUSIONUI_PAD_X}); break;
                case cw::Hint::LeftHand: row.push_back({"G)", "Left Hand", true, FUSIONUI_PAD_LS}); break;
                }
            }
            return row;
        }

        // PlayerInventory_mc in "radialInventory": FO76's SecureTradePlayerInventory panel at the trade
        // menu's right-hand panel position.
        void QuickInventory(const Model& m) {
            std::vector<Item> items;
            items.reserve(m.rows.size());
            for (const auto& row : m.rows)
                items.push_back({.name = row.text, .count = row.count, .equipped = row.equipped, .favorite = row.slot >= 0});
            ListModel list;
            list.SetVisibleRows(13);
            list.SetCount(static_cast<int>(items.size()));
            list.Select(m.state.listIndex);
            // The owner types the search; the field only shows it.
            std::string search = m.state.search;
            fusionui::screens::Panel panel{.title = m.listTitle};
            panel.pager = std::format("Sort: {}", cw::SortLabel(m.state.sort));
            panel.search = &search;
            panel.searchHint = "Search";
            std::vector<std::string> tabs;
            for (int i = 0; i < cw::kCategories; ++i) tabs.emplace_back(cw::CategoryLabel(static_cast<cw::Category>(i)));
            fusionui::fo76::TabBar(tabs, static_cast<int>(m.state.category), {}, "Left)", "Right)");
            fusionui::fo76::InventoryPanel(Side::Other, panel, items, list, true, Nav{});
            if (items.empty()) fo4::Text(1345.0F, 330.0F, 25.0F, m.noItems, theme::Hud(theme::Ink));
        }

        // Turns the vertices drawn since `from` by `angle` round `pivot` (screen pixels).
        void Rotate(int from, ImVec2 pivot, float angle) {
            auto& vertices = fo4::Canvas()->VtxBuffer;
            const float c = std::cos(angle), s = std::sin(angle);
            for (int i = from; i < vertices.Size; ++i) {
                const ImVec2 d{vertices[i].pos.x - pivot.x, vertices[i].pos.y - pivot.y};
                vertices[i].pos = {pivot.x + d.x * c - d.y * s, pivot.y + d.x * s + d.y * c};
            }
        }

        // Bold caps along the circle of radius `r` round the wheel, centred on direction `theta`: each glyph upright to
        // the arc, read clockwise on the upper half and counter-clockwise on the lower, so both read left to right.
        // Shrinks to `room` (arc length) when longer.
        void ArcCaps(std::string_view text, float theta, float r, float cap, float room, ImU32 color, float alpha) {
            if (text.empty()) return;
            if (const float width = CapsWidth(cap, text, true); width > room) cap = std::max(8.0F, cap * room / width);
            const float width = CapsWidth(cap, text, true);
            const bool lower = std::sin(theta) > 0.01F;
            const float turn = lower ? -1.0F : 1.0F;
            for (std::size_t at = 0; at < text.size();) {
                std::size_t next = at + 1;
                while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xC0) == 0x80) ++next;
                const auto glyph = text.substr(at, next - at);
                const float centre = CapsWidth(cap, text.substr(0, at), true) + CapsWidth(cap, glyph, true) / 2 - width / 2;
                const float a = theta + turn * centre / r;
                const float x = kCx + r * std::cos(a), y = kCy + r * std::sin(a);
                const int from = fo4::Canvas()->VtxBuffer.Size;
                FilteredCaps(kShadow, x, y - cap / 2, cap, glyph, color, alpha, true, Align::Center);
                Rotate(from, fo4::Stage(x, y), lower ? a - 1.5707963F : a + 1.5707963F);
                at = next;
            }
        }

        // The wheels' named tabs: solid plates on a ring outside the hotkeys, built like the slots (the dark backer, the
        // shown wheel under the gold highlight and outline, the one the pointer rests on half lit), the name inside.
        void WheelTabs(const Model& m, const Palette& p, float alpha) {
            const int count = static_cast<int>(m.wheels.size());
            if (count < 2) return;
            constexpr float kIn = 300.0F, kOut = 346.0F, kGap = 4.0F, kCap = 13.0F;
            constexpr int kSteps = 24;
            for (int i = 0; i < count; ++i) {
                const float theta = cw::RingTabAngle(i, count);
                const float half = 3.14159265F / static_cast<float>(count);
                const float halfIn = half - kGap / kIn, halfOut = half - kGap / kOut;
                const bool shown = i == m.wheel, hovered = i == m.hoverTab;
                Wedge(theta, kIn, kOut, halfIn, halfOut, Alpha(kBacker, 0.85F * alpha), Alpha(kBacker, 0.85F * alpha));
                if (const float lit = shown ? 1.0F : hovered ? 0.5F : 0.0F; lit > 0.0F) {
                    constexpr float kFill = 84.0F / 256.0F;
                    Wedge(theta, kIn, kOut, halfIn, halfOut, Alpha(theme::Hud(kHighlight), 196.0F / 255.0F * kFill * lit * alpha),
                          Alpha(theme::Hud(kHighlight), 68.0F / 255.0F * kFill * lit * alpha));
                    ImVec2 points[2 * (kSteps + 1)];
                    for (int k = 0; k <= kSteps; ++k) {
                        const float s = -1.0F + 2.0F * static_cast<float>(k) / kSteps;
                        points[k] = Polar(kIn + kOutline / 2, theta + s * (halfIn - kOutline / 2 / kIn));
                        points[2 * kSteps + 1 - k] = Polar(kOut - kOutline / 2, theta + s * (halfOut - kOutline / 2 / kOut));
                    }
                    fo4::Canvas()->AddPolyline(points, 2 * (kSteps + 1), Alpha(p.accent, lit * alpha), ImDrawFlags_Closed, fo4::Px(kOutline));
                }
                auto name = m.wheels[static_cast<std::size_t>(i)];
                if (shown && m.renaming) name += "_";
                constexpr float kMid = (kIn + kOut) / 2;
                ArcCaps(name, theta, kMid, kCap, 2.0F * half * kMid - 24.0F, shown || hovered ? p.accent : p.ink,
                        alpha * (shown || hovered ? 1.0F : 0.75F));
            }
        }
    }

    core::wheel::Facts FactsOf(const Model& model) {
        cw::Facts facts;
        for (std::size_t i = 0; i < model.slots.size(); ++i) facts.occupied[i] = !model.slots[i].name.empty() && model.slots[i].count > 0;
        facts.change = model.change;
        facts.inspect = model.inspect;
        facts.tent = model.tent;
        for (std::size_t i = 0; i < model.slots.size(); ++i) facts.toLeftHand[i] = facts.occupied[i] && model.slots[i].toLeftHand;
        facts.rows = model.rows;
        return facts;
    }

    void Draw(const Model& m, float alpha) {
        const float layers = alpha * (m.state.listOpen ? kListDim : 1.0F);
        const Palette p{theme::Hud(m.palette.ink), theme::Hud(m.palette.accent)};
        // ResolutionDarkeners: the whole screen under black at 0.3.
        fo4::Canvas()->AddRectFilled({0.0F, 0.0F}, ImGui::GetIO().DisplaySize, Alpha(IM_COL32(0, 0, 0, 255), 0.3F * alpha));
        fo4::hud::Anchor(fo4::hud::Edge::Center);
        fo4::Canvas()->AddCircleFilled(fo4::Stage(kCx, kCy), fo4::Px(kDiskR), Alpha(IM_COL32(0x24, 0x2A, 0x2B, 204), alpha), 128);
        RadialFill(kCx, kCy, kDiskR, Alpha(kGradient, 127.0F / 255.0F * alpha), Alpha(kGradient, 25.0F / 255.0F * alpha));
        // Background_mc rolls on at frame 3 and CenterInfo_mc with it.
        if (m.state.openAge >= 2.0F / 30.0F) {
            fo4::Canvas()->AddCircleFilled(fo4::Stage(kDiscX, kDiscY), fo4::Px(kDiscR), Alpha(kBacker, 0.5F * layers), 96);
            CenterInfo(m, p, layers);
        }
        Ring(m, p, layers * RingAlpha(m.state.openAge));
        WheelTabs(m, p, layers * RingAlpha(m.state.openAge));
        const auto facts = fusionui::fo76::wheel::FactsOf(m);
        const auto hints = HintRow(m, facts);
        fusionui::fo76::ButtonHintBar(hints, 960.8F, 1016.35F, Alpha(p.ink, alpha));
        if (m.state.listOpen) QuickInventory(m);
        fo4::hud::Anchor(fo4::hud::Edge::Left);
        Tab(m, p, alpha);
        fo4::hud::Anchor(fo4::hud::Edge::Center);
    }
}
