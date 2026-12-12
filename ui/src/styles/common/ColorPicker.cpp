#include "fusionui/screens/ColorPicker.h"
#include "fusionui/Common.h"
#include "fusionui/fo76/Theme.h"
#include "kit/Localization.h"
#include "styles/Controls.h"
#include "styles/Frames.h"

#include <imgui_internal.h>

#include <algorithm>
#include <charconv>
#include <numbers>
#include <vector>

namespace fusionui::screens {
    namespace {
        using namespace styles::hudDraw;
        using namespace styles::controls;
        namespace frames = styles::frames;
        namespace cp = core::colorpicker;
        using cp::Drag;
        using cp::Part;

        constexpr ImU32 kOpaque = IM_COL32_A_MASK;
        constexpr float kFont = 15, kRingWidth = 0.17F;  // of the wheel's radius
        constexpr int kEditActive = 100, kEditWait = 4;

        Rect ToRect(const cp::Box& box) { return {box.x, box.y, box.w, box.h}; }

        ImVec2 Mouse() {
            const auto origin = At(0, 0);
            const auto& pos = ImGui::GetIO().MousePos;
            return {(pos.x - origin.x) / Px(1), (pos.y - origin.y) / Px(1)};
        }

        struct Wheel {
            float x, y, radius, inner;
            Rect square;
        };
        Wheel WheelOf(const cp::Box& box) {
            const float radius = box.w / 2, inner = radius * (1 - kRingWidth), half = inner * 0.64F;
            const float x = box.x + radius, y = box.y + radius;
            return {x, y, radius, inner, {x - half, y - half, half * 2, half * 2}};
        }

        void Mark(float x, float y, float half, ImU32 ink) {
            auto* list = kit::Canvas();
            list->AddRect(At(x - half, y - half), At(x + half, y + half), IM_COL32_BLACK, 0, 0, Px(4));
            list->AddRect(At(x - half, y - half), At(x + half, y + half), ink, 0, 0, Px(2));
        }

        void DrawWheel(const Wheel& wheel, const cp::Hsv& hsv, ImU32 ink) {
            auto* list = kit::Canvas();
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            constexpr int kSegments = 180, kBands = 3;
            constexpr float kTurn = 2 * std::numbers::pi_v<float>;
            // Inner fringe, body, outer fringe: the fringes fade for a smooth edge.
            const float fringe = 0.5F / Px(1);
            const float rings[kBands + 1]{wheel.inner - fringe, wheel.inner + fringe, wheel.radius - fringe, wheel.radius + fringe};
            list->PrimReserve(kSegments * kBands * 6, kSegments * kBands * 4);
            for (int i = 0; i < kSegments; ++i) {
                const float from = static_cast<float>(i) / kSegments, to = static_cast<float>(i + 1) / kSegments;
                for (int band = 0; band < kBands; ++band) {
                    const auto vertex = [&](int ring, float turn) {
                        const ImU32 alpha = ring == 0 || ring == kBands ? 0 : kOpaque;
                        list->PrimWriteVtx(At(wheel.x + rings[ring] * std::sin(turn * kTurn), wheel.y - rings[ring] * std::cos(turn * kTurn)), uv,
                                           cp::FromHsv({turn * 360, 1, 1}) | alpha);
                    };
                    const auto base = list->_VtxCurrentIdx;
                    vertex(band, from), vertex(band + 1, from), vertex(band + 1, to), vertex(band, to);
                    for (const unsigned corner : {0u, 1u, 2u, 0u, 2u, 3u}) list->PrimWriteIdx(static_cast<ImDrawIdx>(base + corner));
                }
            }
            const auto& sq = wheel.square;
            const auto a = At(sq.x, sq.y), b = At(sq.x + sq.width, sq.y + sq.height);
            const auto hue = cp::FromHsv({hsv.h, 1, 1}) | kOpaque;
            list->AddRectFilledMultiColor(a, b, IM_COL32_WHITE, hue, hue, IM_COL32_WHITE);
            list->AddRectFilledMultiColor(a, b, 0, 0, IM_COL32_BLACK, IM_COL32_BLACK);
            const float middle = (wheel.radius + wheel.inner) / 2, turn = hsv.h / 360 * kTurn;
            Mark(wheel.x + middle * std::sin(turn), wheel.y - middle * std::cos(turn), 6, ink);
            Mark(sq.x + hsv.s * sq.width, sq.y + (1 - hsv.v) * sq.height, 5, ink);
        }

        void DrawBar(const Rect& bar, const cp::State& state, Part row, ImU32 ink) {
            constexpr int kMost = 6;  // a hue bar bends at every 60 degrees
            const int parts = row == Part::Hue ? kMost : 1;
            const auto at = [&](int i) {
                cp::State end = state;
                end.SetValue(row, cp::RangeOf(row).max * static_cast<float>(i) / static_cast<float>(parts));
                if (row == Part::Hue) end.hsv.s = end.hsv.v = 1;
                return end.Color() | kOpaque;
            };
            for (int i = 0; i < parts; ++i) {
                const float w = bar.width / static_cast<float>(parts), x = bar.x + w * static_cast<float>(i);
                const auto from = at(i), to = at(i + 1);
                kit::Canvas()->AddRectFilledMultiColor(At(x, bar.y), At(x + w, bar.y + bar.height), from, to, to, from);
            }
            const float x = bar.x + bar.width * std::clamp(state.Value(row) / cp::RangeOf(row).max, 0.0F, 1.0F);
            kit::Canvas()->AddTriangleFilled(At(x - 6, bar.y - 4), At(x + 6, bar.y - 4), At(x, bar.y + 4), ink);
        }

        std::string RowName(Part row) {
            switch (row) {
            case Part::Hue: return localization::Text("Hue");
            case Part::Saturation: return localization::Text("Saturation");
            case Part::Brightness: return localization::Text("Brightness");
            case Part::Red: return localization::Text("Red");
            case Part::Green: return localization::Text("Green");
            default: return localization::Text("Blue");
            }
        }

        std::string Number(const cp::State& state, Part row) { return std::to_string(std::lround(state.Value(row))); }

        void BeginEdit(cp::State& state, Part part) {
            state.part = part;
            state.text = part == Part::Hex ? cp::HexText(state.Color()) : Number(state, part);
            state.editFrames = 1;
        }

        void Commit(cp::State& state) {
            if (state.part == Part::Hex) {
                if (const auto color = cp::ParseHex(state.text)) state.Set(*color);
                return;
            }
            int value = 0;
            const auto* end = state.text.data() + state.text.size();
            if (const auto parsed = std::from_chars(state.text.data(), end, value); parsed.ec == std::errc{} && parsed.ptr == end)
                state.SetValue(state.part, static_cast<float>(value));
        }

        void EditField(const Rect& r, cp::State& state, ImU32 ink) {
            char buffer[16]{};
            state.text.copy(buffer, sizeof(buffer) - 1);
            ImGui::PushID(&state);
            ImGui::PushFont(Font(false), Px(kFont));
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32_BLACK);
            ImGui::PushStyleColor(ImGuiCol_Text, ink);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0F);
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {Px(6), std::max(0.0F, (Px(r.height) - ImGui::GetFontSize()) / 2)});
            ImGui::SetCursorScreenPos(At(r.x, r.y));
            ImGui::SetNextItemWidth(Px(r.width));
            if (state.editFrames == 1) ImGui::SetKeyboardFocusHere();
            ImGui::InputText("##color", buffer, sizeof(buffer), ImGuiInputTextFlags_AutoSelectAll | (state.part == Part::Hex ? 0 : ImGuiInputTextFlags_CharsDecimal));
            if (ImGui::IsItemActive()) {
                state.text = buffer;
                state.editFrames = kEditActive;
            } else if (state.editFrames == kEditActive) {
                if (!ImGui::IsKeyPressed(ImGuiKey_Escape, false)) state.text = buffer, Commit(state);
                state.editFrames = 0;
            } else if (++state.editFrames > kEditWait) {
                state.editFrames = 0;
            }
            ImGui::PopStyleVar(2);
            ImGui::PopStyleColor(2);
            ImGui::PopFont();
            ImGui::PopID();
        }

        void Field(const Rect& r, const std::string& text, ImU32 ink, Align align, bool selected) {
            if (!selected) Box(r.x, r.y, r.width, r.height, IM_COL32(0, 0, 0, 120));
            kit::Canvas()->AddRect(At(r.x, r.y), At(r.x + r.width, r.y + r.height), Fade(ink, 0.7F), 0, 0, Px(1));
            Text(align == Align::Right ? r.x + r.width - 6 : r.x + 8, TextTop(r.y, r.height, kFont), kFont, text, ink, align, true, r.width - 10);
        }
    }

    bool ColorPicker(ColorPickerState& state, const ColorPickerBox& box, std::span<const std::uint32_t> swatches, const fo4::Nav& nav, bool interactive) {
        const auto ink = fo76::theme::MenuInk();
        const int count = static_cast<int>(swatches.size());
        const auto l = cp::LayoutFor(box, count);
        const auto wheel = WheelOf(l.wheel);
        const auto before = state.Color();
        const auto mouse = Mouse();
        const bool clicked = interactive && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        const auto over = [&](const Rect& r) { return interactive && state.drag == Drag::None && Hover(r); };
        const auto hit = [&](const Rect& r) { return clicked && over(r); };
        const auto pickSwatch = [&] {
            if (state.swatch >= 0 && state.swatch < count) state.Set(swatches[static_cast<std::size_t>(state.swatch)]);
        };

        // The click that ends an edit does nothing else: its value lands after the parts above the field are drawn.
        const bool editing = state.Editing();
        if (state.part == Part::Swatches && count == 0) state.part = Part::Blue;
        state.swatch = std::clamp(state.swatch, 0, std::max(0, count - 1));
        if (interactive && !editing) {
            if (nav.dy != 0) {
                state.Move(nav.dy, count, l.columns);
                if (l.swatchRows > 0) {
                    const int row = state.swatch / l.columns;
                    state.swatchRow = std::clamp(state.swatchRow, row - l.swatchRows + 1, row);
                }
            } else if (nav.dx != 0 && cp::IsRow(state.part)) {
                state.Step(state.part, nav.dx);
            } else if (nav.dx != 0 && state.part == Part::Swatches) {
                state.swatch = std::clamp(state.swatch + nav.dx, 0, count - 1);
            }
            if (nav.accept) {
                if (state.part == Part::Swatches) pickSwatch();
                else if (state.part == Part::Current) state.Set(state.current);
                else BeginEdit(state, state.part);
            }
        }

        if (!interactive || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) state.drag = Drag::None;
        const float dx = mouse.x - wheel.x, dy = mouse.y - wheel.y, distance = std::hypot(dx, dy);
        if (!editing && hit(ToRect(l.wheel))) {
            if (Hover(wheel.square)) state.drag = Drag::Square;
            else if (distance > wheel.inner - 4 && distance < wheel.radius + 4) state.drag = Drag::Ring;
        }
        if (state.drag == Drag::Ring && distance > 0) state.SetValue(Part::Hue, cp::WrapHue(std::atan2(dx, -dy) * 180 / std::numbers::pi_v<float>));
        if (state.drag == Drag::Square) {
            state.SetValue(Part::Saturation, (mouse.x - wheel.square.x) / wheel.square.width * 100);
            state.SetValue(Part::Brightness, (1 - (mouse.y - wheel.square.y) / wheel.square.height) * 100);
        }
        DrawWheel(wheel, state.hsv, ink);

        for (std::size_t i = 0; i < cp::kRows.size(); ++i) {
            const auto row = cp::kRows[i];
            const Rect r{l.rows.x, l.rows.y + l.rowPitch * static_cast<float>(i), l.rows.w, l.rowPitch - 2};
            const bool selected = state.part == row;
            const float numberW = 46, labelW = r.width * 0.34F;
            const Rect number{r.x + r.width - numberW - 2, r.y + 1, numberW, r.height - 2};
            const Rect bar{r.x + labelW + 12, r.y + r.height / 2 - 4, r.width - labelW - numberW - 32, 8};
            const Rect grab{bar.x - 6, r.y, bar.width + 12, r.height};
            if (!editing && hit(r)) {
                state.part = row;
                if (Hover(number)) BeginEdit(state, row);
                else if (Hover(grab)) state.drag = Drag::Row;
            }
            if (state.drag == Drag::Row && selected) state.SetValue(row, std::clamp((mouse.x - bar.x) / bar.width, 0.0F, 1.0F) * cp::RangeOf(row).max);
            if (selected) frames::Highlight(r, ink);
            else if (over(r)) frames::Highlight(r, Fade(ink, 0.25F));
            const auto text = selected ? frames::OnHighlight(ink) : ink;
            Text(r.x + 8, TextTop(r.y, r.height, kFont, true), kFont, frames::Caption(RowName(row)), text, Align::Left, true, labelW - 4);
            DrawBar(bar, state, row, text);
            if (selected && state.Editing()) EditField(number, state, ink);
            else Field(number, Number(state, row), text, Align::Right, selected);
        }

        const Rect hex = ToRect(l.hex);
        if (!editing && hit(hex)) BeginEdit(state, Part::Hex);
        if (state.part == Part::Hex && state.Editing()) {
            EditField(hex, state, ink);
        } else {
            if (state.part == Part::Hex) frames::Highlight(hex, ink);
            Field(hex, "#" + cp::HexText(state.Color()), state.part == Part::Hex ? frames::OnHighlight(ink) : ink, Align::Left, state.part == Part::Hex);
        }

        const float half = l.preview.w / 2;
        const Rect currentBox{l.preview.x + half, l.preview.y, half, l.preview.h};
        if (!editing && hit(currentBox)) state.part = Part::Current, state.Set(state.current);
        Box(l.preview.x, l.preview.y, half, l.preview.h, state.Color() | kOpaque);
        Box(currentBox.x, currentBox.y, currentBox.width, currentBox.height, state.current | kOpaque);
        if (state.part == Part::Current) Mark(currentBox.x + half / 2, currentBox.y + currentBox.height / 2, currentBox.height / 2 - 6, ink);
        const auto caption = [&](float x, const std::string& text) {
            Text(x, l.preview.y + l.preview.h + 3, 13, frames::Caption(text), Fade(ink, 0.8F), Align::Center, true, half - 4);
        };
        caption(l.preview.x + half / 2, localization::Text("New"));
        caption(currentBox.x + half / 2, localization::Text("Current"));

        if (l.swatchRows > 0) {
            const auto area = ToRect(l.swatches);
            if (over(area) && ImGui::GetIO().MouseWheel != 0) state.swatchRow -= static_cast<int>(ImGui::GetIO().MouseWheel);
            state.swatchRow = std::clamp(state.swatchRow, 0, std::max(0, (count - 1) / l.columns + 1 - l.swatchRows));
            const auto now = state.Color();
            for (int i = state.swatchRow * l.columns; i < count && i < (state.swatchRow + l.swatchRows) * l.columns; ++i) {
                const auto column = static_cast<float>(i % l.columns), line = static_cast<float>(i / l.columns - state.swatchRow);
                const Rect cell{area.x + column * l.cell, area.y + line * l.cell, l.cell, l.cell};
                if (!editing && hit(cell)) state.part = Part::Swatches, state.swatch = i, pickSwatch();
                const auto color = swatches[static_cast<std::size_t>(i)] & 0xFFFFFF;
                Box(cell.x + 2, cell.y + 2, cell.width - 4, cell.height - 4, color | kOpaque);
                const bool cursor = state.part == Part::Swatches && state.swatch == i;
                if (cursor || color == now || over(cell))
                    kit::Canvas()->AddRect(At(cell.x + 0.5F, cell.y + 0.5F), At(cell.x + l.cell - 0.5F, cell.y + l.cell - 0.5F), Fade(ink, cursor ? 1.0F : 0.5F), 0, 0, Px(cursor ? 2.0F : 1.0F));
            }
        }
        return state.Color() != before;
    }

    bool ColorPopup(const char* id, ColorPickerState& state, std::span<const std::uint32_t> swatches, ImVec2 place, float scale) {
        constexpr float kWidth = 350, kHeight = 390, kPad = 12;
        const ImVec2 size{kWidth * scale, kHeight * scale}, screen = ImGui::GetIO().DisplaySize;
        ImGui::SetNextWindowPos({std::clamp(place.x, 0.0F, std::max(0.0F, screen.x - size.x)), std::clamp(place.y, 0.0F, std::max(0.0F, screen.y - size.y))},
                                ImGuiCond_Appearing);
        ImGui::SetNextWindowSize(size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::GetColorU32(ImGuiCol_PopupBg) | IM_COL32_A_MASK);
        ImGui::PushStyleColor(ImGuiCol_Border, common::HudColor());
        // The picker reads the keys itself.
        const bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        if (!open) return false;
        std::vector<std::uint32_t> offered;
        const auto offer = [&](std::uint32_t color) {
            if (std::ranges::find(offered, color) == offered.end()) offered.push_back(color);
        };
        for (const auto& preset : cp::kPresets) offer(preset.color);
        for (const auto color : swatches) offer(color & 0xFFFFFF);
        const bool editing = state.Editing();
        const auto nav = ImGui::IsWindowAppearing() ? fo4::Nav{} : fo4::ReadNav();
        fo4::BeginRegion(ImGui::GetWindowPos(), scale);
        const bool changed = ColorPicker(state, {kPad, kPad, kWidth - 2 * kPad, kHeight - 2 * kPad}, offered, nav);
        fo4::EndRegion();
        if (nav.cancel && !editing) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return changed;
    }

    bool ColorSwatch(const char* id, std::uint32_t& color, std::span<const std::uint32_t> swatches, float scale) {
        // Only one popup is open at a time, and only the render thread draws.
        static ColorPickerState picker;
        ImGui::PushID(id);
        const float height = ImGui::GetFrameHeight();
        if (ImGui::ColorButton("##swatch", ImGui::ColorConvertU32ToFloat4(color | kOpaque), ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, {height * 2, height})) {
            picker = ColorPickerState::Open(color & 0xFFFFFF);
            ImGui::OpenPopup("picker");
        }
        ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ImGui::GetColorU32(ImGuiCol_Text, 0.5F));
        const ImVec2 place{ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 4 * scale};
        ImGui::SameLine();
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(("#" + cp::HexText(color)).c_str());
        const bool changed = ColorPopup("picker", picker, swatches, place, scale);
        if (changed) color = picker.Color();
        ImGui::PopID();
        return changed;
    }
}
