#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include "fusionui/modern/Layout.h"
#include "fusionui/modern/GameArt.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/Icons.h"
#include "fusionui/Crosshairs.h"
#include "fusionui/Common.h"
#include "client/KeyCapture.h"
#include "client/SettingsHelp.h"
#include "client/SettingsNav.h"
#include "core/StyleFonts.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Keybindings.h"
#include "fusionui/screens/ColorPicker.h"

#include <Windows.h>
#include <shellapi.h>

#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fusionui::modern::w {
    namespace {
        float Pill(float height) { return theme::CurrentAppearance().family == theme::Family::Modern ? height / 2 : 0.0F; }
        float RowHeight(float normal, float compact) {
            return theme::CurrentAppearance().family == theme::Family::Modern ? theme::Px(compact) : theme::Px(normal);
        }

        void Glyph(ImDrawList* list, const char* glyph, ImVec2 center, float size, ImU32 color) {
            // nullptr is "no icon" (F4FS's settings pages pass it); Modern's unskinned rows reach here with it.
            if (!glyph) return;
            const auto& appearance = theme::CurrentAppearance();
            const auto key = art::IconKey(art::Pack(appearance.iconSet, appearance.family), glyph);
            if (!key.empty() && icons::HasArt(key)) {
                icons::Draw(list, key, center, size, color);
            } else {
                auto* font = theme::CurrentFonts().body;
                if (!font) font = ImGui::GetFont();
                const auto extent = font->CalcTextSizeA(size, FLT_MAX, 0, glyph);
                list->AddText(font, size, {center.x - extent.x / 2, center.y - extent.y / 2}, color, glyph);
            }
        }

        void Selection(ImDrawList* list, ImVec2 min, ImVec2 max) {
            const auto family = theme::CurrentAppearance().family;
            const float line = theme::Px(1), inset = theme::Px(7);
            if (family == theme::Family::Fallout76) {
                const ImU32 edge = theme::SelectionFill(), light = theme::AccentHover;
                const float mid = (min.x + max.x) / 2;
                list->AddRectFilledMultiColor(min, {mid, max.y}, edge, light, light, edge);
                list->AddRectFilledMultiColor({mid, min.y}, max, light, edge, edge, light);
            } else if (family != theme::Family::Skyrim) {
                list->AddRectFilled(min, max, theme::SelectionFill(), theme::Round(6));
            }
            switch (family) {
            case theme::Family::Skyrim: {
                // Fusion HUD's Skyrim highlight (MenuParts Highlight): two fine rules 6 in from the ends, a diamond at each end
                const float in = theme::Px(6), d = theme::Px(3), cy = std::floor((min.y + max.y) / 2);
                list->AddLine({min.x + in, min.y}, {max.x - in, min.y}, theme::Border, line);
                list->AddLine({min.x + in, max.y - line}, {max.x - in, max.y - line}, theme::Border, line);
                for (const float x : {min.x + d + line, max.x - d - line})
                    list->AddQuad({x, cy - d}, {x + d, cy}, {x, cy + d}, {x - d, cy}, theme::Accent, line);
                break;
            }
            case theme::Family::Starfield:
                list->AddRectFilled({min.x, min.y}, {min.x + theme::Px(4), max.y}, theme::Text);
                break;
            case theme::Family::Fallout3:
            case theme::Family::NewVegas:
                list->AddRect(min, max, theme::Accent, 0, 0, line);
                break;
            case theme::Family::Modern:
                list->AddRectFilled({min.x, min.y + inset}, {min.x + line * 3, max.y - inset}, theme::Accent, theme::Round(2));
                break;
            default: break;
            }
        }

        // Skyrim, Starfield and FO3 / FNV app windows wear Fusion HUD's panel frame (skin::FramePane) instead of ImGui's
        // border, over the window background they then draw themselves (FO3 / FNV's fades out to its brackets).
        ImU32 Alpha(ImU32 color, float alpha);

        skin::Look FramedLook() {
            if (skin::Active()) return skin::Look::Themed;
            const auto look = skin::LookFor(theme::CurrentAppearance().family);
            return skin::FramesItself(look) ? look : skin::Look::Themed;
        }

        void DrawWindowFrame(skin::Look look, ImU32 glass) {
            const auto* window = ImGui::GetCurrentWindow();
            auto* list = window->DrawList;
            const ImVec2 min = window->Pos, max{window->Pos.x + window->Size.x, window->Pos.y + window->Size.y};
            const ImU32 line = look == skin::Look::Skyrim ? theme::Border : look == skin::Look::Starfield ? Alpha(theme::Accent, 0.65F) : theme::Accent;
            list->PushClipRect(min, max, false);
            skin::FramePane(list, look, {min.x, min.y, max.x, max.y}, glass, line, theme::Accent, theme::Px(1));
            list->PopClipRect();
        }

        void PositionPopover(const char* id, float width) {
            if (!ImGui::IsPopupOpen(id)) return;
            const auto* viewport = ImGui::GetMainViewport();
            const auto anchor = ImGui::GetItemRectMax();
            const float margin = theme::Px(8);
            const float x = std::clamp(anchor.x - width, viewport->WorkPos.x + margin,
                                       viewport->WorkPos.x + viewport->WorkSize.x - width - margin);
            const float top = viewport->WorkPos.y, bottom = top + viewport->WorkSize.y;
            if (anchor.y > top + viewport->WorkSize.y / 2) {
                const float y = ImGui::GetItemRectMin().y - theme::Px(6);
                ImGui::SetNextWindowPos({std::floor(x), std::floor(y)}, ImGuiCond_None, {0, 1});
                ImGui::SetNextWindowSizeConstraints({width, 0}, {width, std::max(1.0F, y - top - margin)});
                return;
            }
            const float y = anchor.y + theme::Px(6);
            ImGui::SetNextWindowPos({std::floor(x), std::floor(y)});
            ImGui::SetNextWindowSizeConstraints({width, 0}, {width, std::max(1.0F, bottom - y - margin)});
        }

        const nlohmann::json& EmptyObject() {
            static const nlohmann::json empty = nlohmann::json::object();
            return empty;
        }
        const nlohmann::json& EmptyArray() {
            static const nlohmann::json empty = nlohmann::json::array();
            return empty;
        }

        ImU32 Alpha(ImU32 color, float alpha) {
            auto v = ImGui::ColorConvertU32ToFloat4(color);
            v.w *= alpha;
            return ImGui::ColorConvertFloat4ToU32(v);
        }

        bool Styled(const char* label, bool enabled, ImVec2 size, ImU32 fill, ImU32 hover, ImU32 active, ImU32 text) {
            ImGui::PushStyleColor(ImGuiCol_Button, fill);
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, active);
            ImGui::PushStyleColor(ImGuiCol_Text, text);
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
            ImGui::BeginDisabled(!enabled);
            const bool pressed = ImGui::Button(label, size);
            ImGui::EndDisabled();
            ImGui::PopStyleColor(5);
            return pressed;
        }
    }

    const nlohmann::json& Obj(const nlohmann::json& value, std::string_view key) {
        if (!value.is_object()) return EmptyObject();
        const auto found = value.find(key);
        return found != value.end() && found->is_object() ? *found : EmptyObject();
    }

    const nlohmann::json& Arr(const nlohmann::json& value, std::string_view key) {
        if (!value.is_object()) return EmptyArray();
        const auto found = value.find(key);
        return found != value.end() && found->is_array() ? *found : EmptyArray();
    }

    std::string Text(const nlohmann::json& value) {
        if (value.is_string()) return value.get<std::string>();
        if (value.is_boolean()) return value.get<bool>() ? "Yes" : "No";
        if (value.is_number_integer()) return std::to_string(value.get<std::int64_t>());
        if (value.is_number_unsigned()) return std::to_string(value.get<std::uint64_t>());
        if (value.is_number_float()) return Number(value.get<double>());
        if (value.is_null()) return "";
        return value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }

    std::string Str(const nlohmann::json& value, std::string_view key, std::string_view fallback) {
        if (!value.is_object()) return std::string(fallback);
        const auto found = value.find(key);
        if (found == value.end() || found->is_null()) return std::string(fallback);
        auto text = Text(*found);
        return text.empty() ? std::string(fallback) : text;
    }

    double Num(const nlohmann::json& value, std::string_view key, double fallback) {
        if (!value.is_object()) return fallback;
        const auto found = value.find(key);
        return found != value.end() && found->is_number() ? found->get<double>() : fallback;
    }

    bool Bool(const nlohmann::json& value, std::string_view key, bool fallback) {
        if (!value.is_object()) return fallback;
        const auto found = value.find(key);
        if (found == value.end()) return fallback;
        if (found->is_boolean()) return found->get<bool>();
        if (found->is_number()) return found->get<double>() != 0.0;
        return fallback;
    }

    std::string First(std::initializer_list<std::string> values, std::string_view fallback) {
        for (const auto& value : values)
            if (!value.empty()) return value;
        return std::string(fallback);
    }

    std::string Number(double value, int decimals) {
        if (!std::isfinite(value)) return "—";
        auto text = std::format("{:.{}f}", value, decimals);
        if (text.find('.') != std::string::npos) {
            while (!text.empty() && text.back() == '0') text.pop_back();
            if (!text.empty() && text.back() == '.') text.pop_back();
        }
        return text == "-0" ? "0" : text;
    }

    std::string Hex(std::string_view formID) { return formID.empty() ? "—" : "0x" + std::string(formID); }

    bool Matches(const nlohmann::json& value, std::string_view query) {
        if (query.empty()) return true;
        const auto text = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
        const auto lower = [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); };
        return std::search(text.begin(), text.end(), query.begin(), query.end(),
                           [&](char a, char b) { return lower(a) == lower(b); }) != text.end();
    }

    FontScope::FontScope(ImFont* font, float cssSize) { ImGui::PushFont(font, theme::Px(cssSize)); }
    FontScope::~FontScope() { ImGui::PopFont(); }

    ImU32 ToneColor(Tone tone) {
        switch (tone) {
        case Tone::Accent: return theme::Accent;
        case Tone::Ok: return theme::Ok;
        case Tone::Warn: return theme::Warn;
        case Tone::Error: return theme::Error;
        default: return theme::Muted;
        }
    }

    PageGaps Gaps() {
        const float row = ImGui::GetStyle().ItemSpacing.y;
        // A skin's heading is a bar, which sets a section apart by itself.
        return {.row = row, .section = row * (skin::Active() ? 2.0F : 3.0F), .tile = theme::Px(12), .button = theme::Px(6), .indent = theme::Px(16)};
    }

    void SectionBreak() {
        const auto& layout = ImGui::GetCurrentWindow()->DC;
        if (layout.CursorPos.y <= layout.CursorStartPos.y) return;
        const auto gaps = Gaps();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + gaps.section - gaps.row);
    }

    void ScrollbarGap() {
        auto* window = ImGui::GetCurrentWindow();
        if (!window->ScrollbarY) return;
        window->ContentRegionRect.Max.x -= Gaps().row;
        window->WorkRect.Max.x -= Gaps().row;
    }

    void Title(std::string_view text) {
        if (skin::Active()) {
            const std::string caps = skin::Caps(text);
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float h = skin::Px(skin::kTitleSize) + skin::S(6);
            ImGui::Dummy({skin::TextW(skin::kTitleSize, caps, true, skin::kTitleSpacing), h});
            skin::Words(ImGui::GetWindowDrawList(), at.x, at.y + h / 2, skin::kTitleSize, caps, skin::P().accent, true,
                        skin::Al::Left, skin::kTitleSpacing);
            return;
        }
        FontScope font(theme::CurrentFonts().bold, theme::TitleSize);
        // Starfield sets its titles in capitals.
        const std::string shown = theme::CurrentAppearance().family == theme::Family::Starfield ? skin::Caps(text) : std::string(text);
        ImGui::TextUnformatted(shown.c_str());
    }

    namespace {
        void DrawHeading(std::string_view text, int count) {
        const bool page = client::settingshelp::InPage();
        if (page) SectionBreak();
        if (skin::Active()) {
            const auto* window = ImGui::GetCurrentWindow();
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float h = skin::S(skin::kHeadH), x1 = window->WorkRect.Max.x;
            ImGui::Dummy({std::max(1.0F, x1 - at.x), h});
            auto* dl = ImGui::GetWindowDrawList();
            skin::Head(dl, at.x, at.y, x1, at.y + h);
            const std::string caps = skin::Caps(text);
            skin::Words(dl, at.x + skin::S(skin::kHeadTextX), at.y + h / 2, skin::kTextSize, caps,
                        skin::Fo4() ? skin::P().text : skin::P().accent, true);
            if (count >= 0) {
                const float tx = at.x + skin::S(skin::kHeadTextX) + skin::TextW(skin::kTextSize, caps, true) + skin::S(skin::kBadgeGap);
                const ImVec2 back = ImGui::GetCursorScreenPos();
                ImGui::SetCursorScreenPos({tx, at.y + (h - std::max(skin::S(skin::kBadgeH), ImGui::GetFrameHeight())) / 2});
                skin::BadgeItem(std::to_string(count), 0);
                ImGui::SetCursorScreenPos(back);
            }
            return;
        }
        if (!page) ImGui::Dummy({0, theme::Px(2)});
        {
            FontScope font(theme::CurrentFonts().bold, theme::SmallSize);
            ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
            // The game families keep their stencilled capitals but Skyrim (Skin.h Capitals); the modern look reads in sentence case.
            std::string shown(text);
            const auto family = theme::CurrentAppearance().family;
            if (family != theme::Family::Modern && skin::Capitals(skin::LookFor(family)))
                std::ranges::transform(shown, shown.begin(), [](char c) { return static_cast<char>(std::toupper(static_cast<unsigned char>(c))); });
            ImGui::TextUnformatted(shown.c_str());
            ImGui::PopStyleColor();
        }
        if (count >= 0) {
            ImGui::SameLine();
            Badge(std::to_string(count));
        }
        const auto* window = ImGui::GetCurrentWindow();
        const auto y = ImGui::GetCursorScreenPos().y - theme::Px(3);
        window->DrawList->AddLine({window->WorkRect.Min.x, y}, {window->WorkRect.Max.x, y}, theme::Border, 1.0F);
        const auto family = theme::CurrentAppearance().family;
        const float left = window->WorkRect.Min.x, right = window->WorkRect.Max.x, d = theme::Px(3);
        if (family == theme::Family::Skyrim) {
            for (const float x : {left + d, right - d}) {
                const ImVec2 diamond[]{{x, y - d}, {x + d, y}, {x, y + d}, {x - d, y}};
                window->DrawList->AddConvexPolyFilled(diamond, 4, theme::Muted);
            }
        } else if (family == theme::Family::NewVegas) {
            window->DrawList->AddLine({left, y + d}, {right, y + d}, theme::Border);
        } else if (family == theme::Family::Fallout3 || family == theme::Family::Starfield) {
            window->DrawList->AddLine({left, y - d}, {left, y + d}, theme::Accent, theme::Px(2));
            window->DrawList->AddLine({right, y - d}, {right, y + d}, theme::Accent, theme::Px(2));
        }
        }

        // The line cuts the gap under the words in two. On a settings page what follows keeps a row's gap from the line.
        void EndHeading() {
            if (skin::Active() || !client::settingshelp::InPage()) return;
            const auto at = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({at.x, at.y - theme::Px(3)});
            ImGui::Dummy({0, 1});
        }
    }

    void Heading(std::string_view text, int count) {
        DrawHeading(text, count);
        client::settingshelp::NoteHeading(text);
        EndHeading();
    }

    bool HeadingToggle(const char* id, std::string_view text, bool collapsed) {
        DrawHeading(text, -1);
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        auto* window = ImGui::GetCurrentWindow();
        const float left = window->WorkRect.Min.x, right = window->WorkRect.Max.x;
        // The button lies over the heading's own line, so the cursor ends where Heading left it.
        ImGui::SetCursorScreenPos({left, min.y});
        const bool pressed = ImGui::InvisibleButton(id, {right - left, max.y - min.y}, ImGuiButtonFlags_EnableNav);
        const float size = theme::Px(theme::SmallSize);
        if (skin::Active())
            skin::Caret(window->DrawList, right - skin::S(skin::kHeadTextX), (min.y + max.y) / 2, !collapsed, skin::P().accent);
        else
            Glyph(window->DrawList, collapsed ? icon::Right : icon::Down, {right - size, (min.y + max.y) / 2}, size,
                  ImGui::IsItemHovered() ? theme::Text : theme::Muted);
        Tooltip(collapsed ? localization::Text("Show").c_str() : localization::Text("Hide").c_str());
        EndHeading();
        return pressed;
    }

    void Muted(std::string_view text) {
        client::settingshelp::NoteText(text);
        if (skin::Active()) return skin::TextItem(text, skin::P().dim, true);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void Wrapped(std::string_view text, ImU32 color) {
        if (skin::Active()) return skin::TextItem(text, skin::P().text, true);
        ImGui::PushStyleColor(ImGuiCol_Text, color);
        ImGui::PushTextWrapPos(0.0F);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    void Mono(std::string_view text, ImU32 color) {
        FontScope font(theme::CurrentFonts().mono, theme::MonoSize);
        ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? skin::P().text : color);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopStyleColor();
    }

    void Badge(std::string_view text, Tone tone) {
        if (skin::Active()) return skin::BadgeItem(text, static_cast<int>(tone));
        FontScope font(theme::CurrentFonts().bold, 12.5F);
        const auto color = tone == Tone::Neutral ? theme::Muted : ToneColor(tone);
        const ImVec2 pad{theme::Px(7), theme::Px(2)};
        const auto size = ImGui::CalcTextSize(text.data(), text.data() + text.size());
        const auto pos = ImGui::GetCursorScreenPos();
        const ImVec2 box{size.x + pad.x * 2, size.y + pad.y * 2};
        auto* list = ImGui::GetWindowDrawList();
        list->AddRectFilled(pos, {pos.x + box.x, pos.y + box.y}, tone == Tone::Neutral ? theme::Input : Alpha(color, 0.16F), Pill(box.y));
        list->AddText({pos.x + pad.x, pos.y + pad.y}, color, text.data(), text.data() + text.size());
        ImGui::Dummy(box);
    }

    void Callout(std::string_view text, Tone tone) {
        if (skin::Active()) return skin::CalloutItem(text, static_cast<int>(tone));
        const auto color = ToneColor(tone);
        const auto* window = ImGui::GetCurrentWindow();
        const float width = window->WorkRect.Max.x - ImGui::GetCursorScreenPos().x;
        const float pad = theme::Px(10);
        const auto start = ImGui::GetCursorScreenPos();
        auto* list = ImGui::GetWindowDrawList();
        list->ChannelsSplit(2);
        list->ChannelsSetCurrent(1);
        ImGui::SetCursorScreenPos({start.x + pad + theme::Px(3), start.y + pad});
        ImGui::PushTextWrapPos(start.x + width - pad - window->Pos.x + window->Scroll.x);
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Text);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        const float bottom = ImGui::GetItemRectMax().y + pad;
        list->ChannelsSetCurrent(0);
        list->AddRectFilled(start, {start.x + width, bottom}, Alpha(color, 0.10F), theme::Round(6));
        list->AddRectFilled(start, {start.x + theme::Px(3), bottom}, color, theme::Round(6), ImDrawFlags_RoundCornersLeft);
        list->ChannelsMerge();
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy({width, bottom - start.y});
    }

    void EmptyState(std::string_view text) {
        const auto avail = ImGui::GetContentRegionAvail();
        const auto size = ImGui::CalcTextSize(text.data(), text.data() + text.size(), false, avail.x * 0.8F);
        ImGui::SetCursorPos({ImGui::GetCursorPosX() + std::max(0.0F, (avail.x - size.x) / 2),
                             ImGui::GetCursorPosY() + std::max(theme::Px(12), std::min(avail.y * 0.3F, theme::Px(80)))});
        ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? skin::P().dim : theme::Faint);
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + avail.x * 0.8F);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    namespace {
        struct RowState {
            bool open{};
            ImVec2 top{};
            float width{};
            float bottom{};  // of the wrapped name
            float reset{};   // the room RowReset took from the control
            bool pointedAt{};  // by the mouse or the controller, once ended
            std::string label;
        };
        RowState& CurrentRow() { return common::ContextSlot<RowState>(); }

        // Skinned buttons are shorter than a row's name line.
        void CentreInRow() {
            const auto& row = CurrentRow();
            if (row.open && ImGui::GetCursorScreenPos().y == row.top.y)
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0F, (ImGui::GetFrameHeight() - skin::S(skin::kButtonH)) / 2));
        }

        bool SkinButton(const char* label, bool enabled, ImVec2 size, bool danger, bool primary) {
            CentreInRow();
            return skin::ButtonItem(label, enabled, size, danger, primary);
        }
    }

    bool Button(const char* label, bool enabled, ImVec2 size) {
        if (skin::Active()) return SkinButton(label, enabled, size, false, false);
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::Button(label, size);
        ImGui::EndDisabled();
        return pressed;
    }

    bool Primary(const char* label, bool enabled, ImVec2 size) {
        if (skin::Active()) return SkinButton(label, enabled, size, false, true);
        return Styled(label, enabled, size, theme::Accent, theme::AccentHover, theme::AccentMuted, theme::OnAccent);
    }

    bool Danger(const char* label, bool enabled, ImVec2 size) {
        if (skin::Active()) return SkinButton(label, enabled, size, true, false);
        return Styled(label, enabled, size, theme::ErrorFill, Alpha(theme::Error, 0.30F), Alpha(theme::Error, 0.45F), theme::Error);
    }

    bool BeginConfirm(const char* id, std::string_view title, std::string_view text) {
        const bool skinned = skin::Active();
        const float pad = skinned ? skin::S(14) : theme::Px(18);
        ImGui::SetNextWindowSize({skinned ? skin::S(360) : theme::Px(460), 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {pad, pad});
        if (skinned) {
            ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0);
            ImGui::PushStyleColor(ImGuiCol_PopupBg, 0);
        }
        const bool open = ImGui::BeginPopup(id, ImGuiWindowFlags_NoSavedSettings);
        if (skinned) {
            ImGui::PopStyleColor();
            ImGui::PopStyleVar();
        }
        ImGui::PopStyleVar();
        if (!open) return false;
        if (skinned) {
            auto* dl = ImGui::GetWindowDrawList();
            const auto pos = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
            skin::Box(dl, pos.x, pos.y, pos.x + size.x, pos.y + size.y, skin::P().bg);
            skin::Pane(dl, {pos.x, pos.y, pos.x + size.x, pos.y + size.y});
        }
        Heading(title);
        Wrapped(text);
        ImGui::Dummy({0, pad / 2});
        return true;
    }

    namespace {
    bool IconTinted(const char* id, const char* glyph, const char* tooltip, bool active, bool enabled, ImU32 ink) {
        const float side = ImGui::GetFrameHeight();
        if (skin::Active()) {
            ImGui::PushID(id);
            ImGui::BeginDisabled(!enabled);
            const bool pressed = ImGui::InvisibleButton("##icon", {side, side}, ImGuiButtonFlags_EnableNav);
            const bool hover = ImGui::IsItemHovered();
            ImGui::EndDisabled();
            const auto mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
            auto* dl = ImGui::GetWindowDrawList();
            const auto& p = skin::P();
            Glyph(dl, glyph, {(mn.x + mx.x) / 2, (mn.y + mx.y) / 2}, skin::Px(skin::kTextSize),
                  !enabled ? p.dim : ink ? ink : (active || hover) ? p.accent : p.text);
            if (tooltip) Tooltip(tooltip);
            ImGui::PopID();
            return pressed && enabled;
        }
        ImGui::PushID(id);
        ImGui::PushStyleColor(ImGuiCol_Button, active ? theme::AccentSoft : IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_Text, active ? theme::Accent : theme::Muted);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, ImGui::GetStyle().FramePadding.y});
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::Button("##icon", {side, side});
        const auto pos = ImGui::GetItemRectMin();
        Glyph(ImGui::GetWindowDrawList(), glyph, {pos.x + side / 2, pos.y + side / 2},
              ImGui::GetFontSize(), ImGui::GetColorU32(ink));
        ImGui::EndDisabled();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(3);
        if (tooltip) Tooltip(tooltip);
        ImGui::PopID();
        return pressed;
    }
    }

    bool Icon(const char* id, const char* glyph, const char* tooltip, bool active, bool enabled) {
        return IconTinted(id, glyph, tooltip, active, enabled, skin::Active() ? 0 : active ? theme::Accent : theme::Muted);
    }

    bool NavigationItem(const char* id, const char* label, const char* glyph, bool selected, bool* expanded) {
        // A page is only the open one in the mod that is open.
        if (client::settingsnav::InOtherMod()) selected = false;
        if (skin::Active() && !expanded) {
            const bool pressed = skin::NavPage(id, label, selected);
            client::settingsnav::NoteLink(pressed);
            if (selected) {
                ImGui::SetItemDefaultFocus();
                client::settingsnav::NoteSelected();
            }
            Tooltip(label);
            return pressed;
        }
        if (expanded) ImGui::BeginGroup();
        const auto pos = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = RowHeight(44, 32);
        const float toggleWidth = expanded ? height : 0.0F;
        ImGui::PushStyleColor(ImGuiCol_Header, {0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, {0, 0, 0, 0});
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, {0, 0, 0, 0});
        const bool pressed = ImGui::Selectable(id, selected, ImGuiSelectableFlags_None, {width - toggleWidth, height});
        client::settingsnav::NoteLink(pressed);
        ImGui::PopStyleColor(3);
        auto* list = ImGui::GetWindowDrawList();
        const ImVec2 end{pos.x + width, pos.y + height};
        if (selected) {
            Selection(list, pos, end);
        } else if (ImGui::IsItemHovered()) list->AddRectFilled(pos, end, theme::Surface, theme::Round(6));
        const float textSize = theme::Px(theme::BodySize), y = pos.y + (height - textSize) / 2;
        Glyph(list, glyph, {pos.x + theme::Px(22), pos.y + height / 2}, textSize,
              selected ? theme::SelectionText() : theme::Muted);
        auto* font = theme::CurrentFonts().body ? theme::CurrentFonts().body : ImGui::GetFont();
        const auto shown = skin::Shortened(label, end.x - toggleWidth - pos.x - theme::Px(44), [&](std::string_view text) {
            return font->CalcTextSizeA(textSize, FLT_MAX, 0, text.data(), text.data() + text.size()).x;
        });
        list->AddText(font, textSize, {pos.x + theme::Px(44), y}, selected ? theme::SelectionText() : theme::Muted, shown.c_str());
        if (selected) {
            ImGui::SetItemDefaultFocus();
            client::settingsnav::NoteSelected();
        }
        Tooltip(label);
        if (expanded) {
            ImGui::SameLine(0, 0);
            const float inset = (height - ImGui::GetFrameHeight()) / 2;
            ImGui::SetCursorScreenPos({end.x - height + inset, pos.y + inset});
            ImGui::PushID(id);
            if (IconTinted("pages", *expanded ? icon::Down : icon::Right,
                           *expanded ? localization::Text("Hide pages").c_str() : localization::Text("Show pages").c_str(), false, true,
                           skin::Active() ? 0 : selected ? theme::SelectionText() : theme::Muted)) *expanded = !*expanded;
            ImGui::PopID();
            ImGui::EndGroup();
        }
        return pressed;
    }

    bool NavigationGroup(const char* id, const char* label, const char* glyph, bool selected, bool open) {
        const bool pressed = NavigationItem(id, label, glyph, selected);
        if (client::settingsnav::InOtherMod()) selected = false;
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        auto* list = ImGui::GetWindowDrawList();
        const float y = (min.y + max.y) / 2;
        if (skin::Active()) {
            skin::Caret(list, min.x + skin::S(skin::kNavCaretX), y, open, selected ? skin::P().inkOnSel : skin::P().text, false);
        } else {
            Glyph(list, open ? icon::Down : icon::Right, {max.x - theme::Px(18), y}, theme::Px(theme::BodySize) * 0.8F,
                  selected ? theme::SelectionText() : theme::Muted);
        }
        return pressed;
    }

    void BeginNavigationPages() { ImGui::Indent(Gaps().indent); }
    void EndNavigationPages() { ImGui::Unindent(Gaps().indent); }

    bool Switch(const char* label, bool on, bool enabled) {
        if (skin::Active()) return skin::SwitchItem(label, on, enabled);
        const float height = theme::Px(18), width = theme::Px(32);
        const auto pos = ImGui::GetCursorScreenPos();
        const auto labelSize = ImGui::CalcTextSize(label, nullptr, true);
        const float rowHeight = std::max(height, ImGui::GetFrameHeight());
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::InvisibleButton(label, {width + theme::Px(10) + labelSize.x, rowHeight}, ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        ImGui::EndDisabled();
        auto* list = ImGui::GetWindowDrawList();
        const float top = pos.y + (rowHeight - height) / 2;
        const auto track = on ? theme::Accent : (hovered ? theme::Border : theme::Input);
        list->AddRectFilled({pos.x, top}, {pos.x + width, top + height}, enabled ? track : theme::Input, Pill(height));
        list->AddRect({pos.x, top}, {pos.x + width, top + height}, on ? theme::Accent : theme::Border, Pill(height));
        const float knob = height / 2 - theme::Px(3);
        list->AddCircleFilled({on ? pos.x + width - height / 2 : pos.x + height / 2, top + height / 2}, knob,
                              on ? theme::OnAccent : theme::Muted);
        client::settingshelp::MarkControl(label);
        const char* end = ImGui::FindRenderedTextEnd(label);
        list->AddText({pos.x + width + theme::Px(10), pos.y + (rowHeight - labelSize.y) / 2}, enabled ? theme::Text : theme::Faint, label, end);
        return pressed && enabled;
    }

    namespace {

        int Dropdown(std::span<const std::string> labels, int current) {
            int clicked = -1;
            float widest = 0;
            for (const auto& label : labels) widest = std::max(widest, ImGui::CalcTextSize(label.c_str()).x);
            const float width = std::max(theme::Px(260), widest + ImGui::GetFrameHeight() + ImGui::GetStyle().FramePadding.x * 4);
            ImGui::SetNextItemWidth(std::min(ImGui::GetContentRegionAvail().x, width));
            const bool known = current >= 0 && current < static_cast<int>(labels.size());
            if (ImGui::BeginCombo("##dropdown", known ? labels[static_cast<std::size_t>(current)].c_str() : "")) {
                for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
                    ImGui::PushID(i);
                    if (ImGui::Selectable(labels[static_cast<std::size_t>(i)].c_str(), i == current)) clicked = i;
                    if (i == current) ImGui::SetItemDefaultFocus();
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
            client::settingshelp::MarkControl();
            return clicked;
        }
    }

    int Segmented(const char* id, std::span<const char* const> labels, int current) {
        int clicked = -1;
        ImGui::PushID(id);
        const float between = Gaps().button;
        if (client::settingshelp::InPage()) {
            std::vector<std::string> shown;
            float width = 0;
            for (const char* label : labels) {
                shown.push_back(localization::Text(label));
                width += (skin::Active() ? skin::ButtonWidth(shown.back())
                                         : ImGui::CalcTextSize(shown.back().c_str()).x + ImGui::GetStyle().FramePadding.x * 2) + between;
            }
            if (labels.size() > 3 || width > ImGui::GetContentRegionAvail().x) {
                clicked = Dropdown(shown, current);
                ImGui::PopID();
                return clicked;
            }
            if (skin::Active()) CentreInRow();
        }
        // The row's last ImGui item is the button pointed at, over the whole row's rectangle, so a Tooltip covers every button.
        auto& g = *ImGui::GetCurrentContext();
        ImGuiLastItemData item{};
        ImRect row;
        bool held = false;
        const float top = ImGui::GetCursorPosY();
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {between, ImGui::GetStyle().ItemSpacing.y});
        for (int i = 0; i < static_cast<int>(labels.size()); ++i) {
            if (i > 0) {
                ImGui::SameLine();
                ImGui::SetCursorPosY(top);
            }
            ImGui::PushID(i);
            const bool selected = i == current;
            // Each button sits under PushID(i), so the translated label is safe as its id.
            const auto label = localization::Text(labels[static_cast<std::size_t>(i)]);
            if (selected ? Primary(label.c_str()) : Button(label.c_str())) clicked = i;
            if (i == 0) row = g.LastItemData.Rect;
            row.Add(g.LastItemData.Rect);
            const bool pointed = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled);
            if (pointed || !held) item = g.LastItemData;
            held = held || pointed;
            ImGui::PopID();
        }
        if (!labels.empty()) {
            item.Rect = row;
            g.LastItemData = item;
            client::settingshelp::MarkControl();
        }
        ImGui::PopStyleVar();
        ImGui::PopID();
        return clicked;
    }

    bool Hotkey(const char* id, int& vk, float width) {
        ImGui::PushID(id);
        auto* storage = ImGui::GetStateStorage();
        const auto stateId = ImGui::GetID("listening");
        auto state = static_cast<client::KeyCapture>(storage->GetInt(stateId));
        const bool idle = state == client::KeyCapture::Idle;
        const auto label = idle ? keys::KeyName(keys::FromVirtualKey(static_cast<unsigned>(vk)))
                                : localization::Text("Press a key (Esc cancels, Backspace clears)");
        if (Button(std::format("{}###key", label).c_str(), true, {width, 0}))
            state = idle ? client::KeyCapture::Waiting : client::KeyCapture::Idle;
        const bool changed = client::StepKeyCapture(state, vk, ImGui::GetItemID());
        client::settingshelp::MarkControl();
        storage->SetInt(stateId, static_cast<int>(state));
        ImGui::PopID();
        return changed;
    }

    bool Search(const char* id, char* buffer, std::size_t size, const char* hint, float width) {
        const auto pos = ImGui::GetCursorScreenPos();
        const float iconSpace = theme::Px(28);
        ImGui::SetNextItemWidth(width);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {iconSpace, ImGui::GetStyle().FramePadding.y});
        const bool changed = ImGui::InputTextWithHint(id, hint, buffer, size);
        ImGui::PopStyleVar();
        const float height = ImGui::GetItemRectSize().y;
        if (skin::Active())
            skin::Frame1(ImGui::GetWindowDrawList(), pos.x, pos.y, ImGui::GetItemRectMax().x, ImGui::GetItemRectMax().y, skin::P().edge);
        Glyph(ImGui::GetWindowDrawList(), icon::Search, {pos.x + iconSpace / 2, pos.y + height / 2}, ImGui::GetFontSize(),
              skin::Active() ? skin::P().dim : theme::Muted);
        return changed;
    }

    void SliderLimits(ImVec2 frameMin, ImVec2 frameMax, const char* minText, const char* maxText, const char* valueText) {
        auto* font = ImGui::GetFont();
        const float size = ImGui::GetFontSize() * 0.85F;
        const auto width = [&](const char* text) { return font->CalcTextSizeA(size, FLT_MAX, 0.0F, text).x; };
        const float valueWidth = ImGui::CalcTextSize(valueText).x;
        const float padding = ImGui::GetStyle().FramePadding.x;
        if (!layout::SliderLimitsFit(frameMax.x - frameMin.x, width(minText), width(maxText), valueWidth, padding)) {
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetItemTooltip("%s", localization::Format("{} to {}", minText, maxText).c_str());
            return;
        }
        auto* list = ImGui::GetWindowDrawList();
        const float y = (frameMin.y + frameMax.y - size) / 2;
        const ImU32 ink = skin::Active() ? skin::P().dim : theme::Muted;
        if (skin::Active()) skin::Frame1(list, frameMin.x, frameMin.y, frameMax.x, frameMax.y, skin::P().edge);
        list->AddText(font, size, {frameMin.x + padding, y}, ink, minText);
        list->AddText(font, size, {frameMax.x - padding - width(maxText), y}, ink, maxText);
    }

    bool SliderFloat(const char* id, float& value, float min, float max, const char* format, ImGuiSliderFlags flags) {
        if (skin::Active()) {
            const bool moved = skin::SliderFloatItem(id, value, min, max, format, flags);
            client::settingshelp::MarkControl();
            return moved;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool changed = ImGui::SliderFloat(id, &value, min, max, format, flags);
        client::settingshelp::MarkControl();
        char low[32], high[32], current[32];
        ImFormatString(low, sizeof(low), format, min);
        ImFormatString(high, sizeof(high), format, max);
        ImFormatString(current, sizeof(current), format, value);
        SliderLimits(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), low, high, current);
        return changed;
    }

    bool SliderInt(const char* id, int& value, int min, int max, const char* format, ImGuiSliderFlags flags) {
        if (skin::Active()) {
            const bool moved = skin::SliderIntItem(id, value, min, max, format, flags);
            client::settingshelp::MarkControl();
            return moved;
        }
        ImGui::SetNextItemWidth(-FLT_MIN);
        const bool changed = ImGui::SliderInt(id, &value, min, max, format, flags);
        client::settingshelp::MarkControl();
        char low[32], high[32], current[32];
        ImFormatString(low, sizeof(low), format, min);
        ImFormatString(high, sizeof(high), format, max);
        ImFormatString(current, sizeof(current), format, value);
        SliderLimits(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), low, high, current);
        return changed;
    }

    int Pager(const char* id, int page, int pageCount) {
        int delta = 0;
        ImGui::PushID(id);
        if (Icon("prev", icon::Left, localization::Text("Previous page").c_str(), false, page > 0)) delta = -1;
        ImGui::SameLine(0, theme::Px(4));
        const auto label = std::format("{} / {}", page + 1, std::max(1, pageCount));
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, theme::Muted);
        ImGui::TextUnformatted(label.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(0, theme::Px(4));
        if (Icon("next", icon::Right, localization::Text("Next page").c_str(), false, page + 1 < pageCount)) delta = 1;
        ImGui::PopID();
        return delta;
    }

    void BeginRow(std::string_view label, bool changed) {
        auto& row = CurrentRow();
        row = {.open = true, .top = ImGui::GetCursorScreenPos(), .width = ImGui::GetContentRegionAvail().x, .label = std::string(label)};
        // Every row's controls get their own ID scope, so pages can name them "##on" in each row.
        ImGui::PushID(label.data(), label.data() + label.size());
        const float indent = Gaps().indent, control = std::min(theme::Px(400), row.width * 0.46F);
        if (changed) {
            const float y = row.top.y + ImGui::GetFrameHeight() / 2;
            ImGui::GetWindowDrawList()->AddCircleFilled({row.top.x + theme::Px(5), y}, theme::Px(4), skin::Active() ? skin::P().accent : theme::Accent);
            client::settingshelp::NoteChanged();
        }
        const float x = ImGui::GetCursorPosX();
        ImGui::SetCursorPosX(x + indent);
        ImGui::AlignTextToFramePadding();
        ImGui::PushTextWrapPos(x + control - theme::Px(12));
        ImGui::TextUnformatted(label.data(), label.data() + label.size());
        ImGui::PopTextWrapPos();
        row.bottom = std::max(ImGui::GetItemRectMax().y, row.top.y + ImGui::GetFrameHeight());
        ImGui::SameLine();
        ImGui::SetCursorScreenPos({row.top.x + control, row.top.y});
        ImGui::BeginGroup();
    }

    bool RowReset(bool live, const char* tooltip) {
        auto& row = CurrentRow();
        const float side = skin::Active() ? skin::S(skin::kResetW) : ImGui::GetFrameHeight();
        bool pressed = false;
        if (live) {
            const auto control = ImGui::GetCursorScreenPos();
            ImGui::SetCursorScreenPos({row.top.x + row.width - side, row.top.y});
            ImGui::PushID(row.label.c_str());
            pressed = skin::Active() ? ResetButton("##rowReset", true) : Icon("##rowReset", icon::Refresh);
            if (tooltip) Tooltip(tooltip);
            ImGui::PopID();
            ImGui::SameLine(0, 0);
            ImGui::SetCursorScreenPos(control);
        }
        auto* window = ImGui::GetCurrentWindow();
        row.reset = side + theme::Px(8);
        window->ContentRegionRect.Max.x -= row.reset;
        window->WorkRect.Max.x -= row.reset;
        return pressed;
    }

    void EndRow(std::string_view help) {
        ImGui::EndGroup();
        ImGui::PopID();
        auto& row = CurrentRow();
        if (row.reset > 0) {
            auto* own = ImGui::GetCurrentWindow();
            own->ContentRegionRect.Max.x += row.reset;
            own->WorkRect.Max.x += row.reset;
            row.reset = 0;
        }
        client::settingshelp::CheckTarget(row.label);
        row.open = false;
        const float gap = ImGui::GetStyle().ItemSpacing.y;
        const float bottom = std::max(row.bottom, ImGui::GetItemRectMax().y);
        ImGui::SetCursorScreenPos({row.top.x, bottom});
        ImGui::Dummy({0, 0});
        auto& g = *ImGui::GetCurrentContext();
        auto* window = ImGui::GetCurrentWindow();
        const ImRect area(row.top.x, row.top.y, row.top.x + row.width, bottom);
        const bool focused = g.NavCursorVisible && g.NavWindow == window &&
                             area.Contains(ImGui::WindowRectRelToAbs(window, window->NavRectRel[ImGuiNavLayer_Main]).GetCenter());
        const bool hovered = !g.NavCursorVisible && ImGui::IsWindowHovered() && ImGui::IsMouseHoveringRect(area.Min, area.Max);
        row.pointedAt = focused || hovered;
        if (!client::settingshelp::InPage()) {
            if (!help.empty() && (focused || hovered)) ImGui::SetTooltip("%.*s", static_cast<int>(help.size()), help.data());
            return;
        }
        client::settingshelp::Offer(help, focused || hovered);
        if (focused || hovered)
            window->DrawList->AddRectFilled({area.Min.x, area.Min.y - gap / 2}, {area.Max.x, area.Max.y + gap / 2}, IM_COL32(255, 255, 255, 14));
    }

    void RowHelp(std::string_view help) {
        const bool pointedAt = CurrentRow().pointedAt;
        if (help.empty() || !pointedAt) return;
        if (client::settingshelp::InPage()) client::settingshelp::Offer(help, true);
        else ImGui::SetTooltip("%.*s", static_cast<int>(help.size()), help.data());
    }

    bool Tile(const char* id, const char* glyph, std::string_view title, std::string_view summary, std::string_view status, float width) {
        const float height = theme::Px(58), size = ImGui::GetFontSize(), textX = theme::Px(52), arrow = theme::Px(34);
        const ImU32 accent = skin::Active() ? skin::P().accent : theme::Accent, dim = skin::Active() ? skin::P().dim : theme::Muted;
        const ImU32 ink = skin::Active() ? skin::P().text : theme::Text;
        const auto textWidth = [](std::string_view text) { return ImGui::CalcTextSize(text.data(), text.data() + text.size()).x; };
        const auto min = ImGui::GetCursorScreenPos();
        const ImVec2 max{min.x + width, min.y + height};
        const bool pressed = ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        std::string what(summary);
        for (auto kept = summary; textWidth(what) > width - textX - arrow;) {
            const auto comma = kept.rfind(", ");
            if (comma == std::string_view::npos) break;
            kept = kept.substr(0, comma);
            what = std::string(kept) + ", ...";
        }
        auto* list = ImGui::GetWindowDrawList();
        const auto text = [&](float x, float y, ImU32 color, std::string_view shown) {
            list->AddText({x, y}, color, shown.data(), shown.data() + shown.size());
        };
        list->AddRectFilled(min, max, IM_COL32(0, 0, 0, 90));
        list->AddRect(min, max, hovered ? accent : IM_COL32(128, 128, 128, 90));
        // Not Glyph(): its game art shows a weapon for the crosshairs, which here stand for a page.
        if (glyph) {
            auto* font = theme::CurrentFonts().body ? theme::CurrentFonts().body : ImGui::GetFont();
            const float iconSize = size * 1.15F;
            const auto extent = font->CalcTextSizeA(iconSize, FLT_MAX, 0, glyph);
            list->AddText(font, iconSize, {min.x + theme::Px(26) - extent.x / 2, (min.y + max.y - extent.y) / 2}, accent, glyph);
        }
        const float top = min.y + height / 2 - size - theme::Px(3), statusX = max.x - arrow - textWidth(status);
        text(statusX, top, dim, status);
        list->PushClipRect(min, {statusX - theme::Px(8), max.y}, true);
        text(min.x + textX, top, ink, title);
        list->PopClipRect();
        list->PushClipRect(min, {max.x - theme::Px(26), max.y}, true);
        text(min.x + textX, min.y + height / 2 + theme::Px(3), dim, what);
        list->PopClipRect();
        text(max.x - theme::Px(20), (min.y + max.y - size) / 2, accent, "\xE2\x80\xBA");
        return pressed;
    }

    LinkRowEvents LinkRow(const char* id, std::string_view title, std::string_view summary, const bool* on, bool enabled,
                          const std::function<void()>& status, std::string_view switchHelp) {
        LinkRowEvents events;
        // A page of these alone keeps the description strip, so it does not come and go between pages.
        if (client::settingshelp::InPage()) client::settingshelp::Offer({}, false);
        constexpr auto flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_PadOuterX;
        // Without a summary it is as high as any other row.
        const ImVec2 pad{ImGui::GetStyle().CellPadding.x, summary.empty() ? 0.0F : ImGui::GetStyle().FramePadding.y};
        ImGui::PushStyleVar(ImGuiStyleVar_CellPadding, pad);
        if (!ImGui::BeginTable(id, 3, flags)) {
            ImGui::PopStyleVar();
            return events;
        }
        ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("Status", ImGuiTableColumnFlags_WidthFixed, theme::Px(130));
        ImGui::TableSetupColumn("On", ImGuiTableColumnFlags_WidthFixed, theme::Px(56));
        ImGui::TableNextRow();
        // A table reads the padding again as each row starts.
        ImGui::PopStyleVar();
        ImGui::TableNextColumn();
        const float top = ImGui::GetCursorScreenPos().y, indent = Gaps().indent - pad.x;
        ImGui::Indent(indent);
        if (summary.empty()) ImGui::AlignTextToFramePadding();
        events.opened = ImGui::Selectable(std::format("{}  \xE2\x80\xBA###open", title).c_str(), false);
        if (ImGui::IsItemHovered()) Tooltip(localization::Text("Open its options").c_str());
        if (!summary.empty()) Muted(summary);
        ImGui::Unindent(indent);
        const float height = std::max(ImGui::GetFrameHeight(), ImGui::GetItemRectMax().y - top);
        const float drop = (height - ImGui::GetFrameHeight()) / 2;
        ImGui::TableNextColumn();
        // A skin's badge stands in the middle of a control's height by itself.
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (skin::Active() ? drop : (height - theme::Px(12.5F) - theme::Px(4)) / 2));
        if (status) status();
        ImGui::TableNextColumn();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + drop);
        if (on) {
            events.switched = Switch("##on", *on, enabled);
            if (!switchHelp.empty()) Tooltip(std::string(switchHelp).c_str());
        }
        ImGui::EndTable();
        return events;
    }

    void BeginSettingsPage(const char* id) {
        const float height = ImGui::GetContentRegionAvail().y - client::settingshelp::StripHeight() - theme::Px(16);
        ImGui::BeginChild(id, {0, std::max(theme::Px(100), height)}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
        ScrollbarGap();
        client::settingshelp::Begin();
    }

    void EndSettingsPage() {
        const auto help = client::settingshelp::End();
        ImGui::EndChild();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + theme::Px(16) - ImGui::GetStyle().ItemSpacing.y);
        const auto min = ImGui::GetCursorScreenPos();
        const ImVec2 size{ImGui::GetContentRegionAvail().x, client::settingshelp::StripHeight()};
        client::settingshelp::DrawStrip(help, min, {min.x + size.x, min.y + size.y});
        ImGui::Dummy(size);
    }

    void Tooltip(const char* text) {
        if (client::settingshelp::NoteHelp(text)) return;
        if (client::settingshelp::IsControl()) {
            if (*text) client::settingshelp::Offer(text, ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled));
            return;
        }
        if (!ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) return;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(8), theme::Px(6)});
        // ImGui keeps a tooltip on screen only while it is narrower than the screen, so wrap long hints.
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(theme::Px(360));
        ImGui::TextUnformatted(text);
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
        ImGui::PopStyleVar();
    }

    bool ColorChooser(const char* id, std::array<float, 3>& rgb, const std::array<float, 3>& fallback, bool offerHud) {
        const auto same = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
            for (std::size_t i = 0; i < a.size(); ++i)
                if (std::abs(a[i] - b[i]) > 0.003F) return false;
            return true;
        };
        const auto hudColor = ImGui::ColorConvertU32ToFloat4(common::HudColor());
        const std::array hud{hudColor.x, hudColor.y, hudColor.z};
        const auto before = rgb;

        ImGui::PushID(id);
        const auto packed = [](const std::array<float, 3>& c) { return ImGui::ColorConvertFloat4ToU32({c[0], c[1], c[2], 0}); };
        const auto pick = [&](std::uint32_t color) {
            const auto picked = ImGui::ColorConvertU32ToFloat4(color);
            rgb = {picked.x, picked.y, picked.z};
        };
        const std::array swatches{packed(hud), packed(fallback)};
        auto color = packed(rgb);
        if (screens::ColorSwatch("##edit", color, swatches, theme::Px(1.2F))) pick(color);
        const float swatch = theme::Px(24);
        for (bool first = true; const auto& preset : core::colorpicker::kPresets) {
            if (!std::exchange(first, false)) ImGui::SameLine(0, theme::Px(6));
            if (ImGui::ColorButton(preset.name, ImGui::ColorConvertU32ToFloat4(preset.color | IM_COL32_A_MASK), ImGuiColorEditFlags_NoTooltip, {swatch, swatch}))
                pick(preset.color);
            Tooltip(localization::Text(preset.name).c_str());
        }
        if (offerHud) {
            ImGui::SameLine(0, theme::Px(6));
            if (ImGui::ColorButton(localization::Text("HUD color").c_str(), {hud[0], hud[1], hud[2], 1.0F}, ImGuiColorEditFlags_NoTooltip, {swatch, swatch})) rgb = hud;
            Tooltip(localization::Text("HUD color").c_str());
            if (Button(localization::Text("Match HUD").c_str(), !same(rgb, hud))) rgb = hud;
            ImGui::SameLine();
        }
        if (Button(localization::Text("Reset").c_str(), !same(rgb, fallback))) rgb = fallback;
        Tooltip(localization::Format("Default #{:02X}{:02X}{:02X}", std::lround(fallback[0] * 255), std::lround(fallback[1] * 255), std::lround(fallback[2] * 255))
                    .c_str());
        ImGui::PopID();
        return rgb != before;
    }

    bool BeginProperties(const char* id) {
        if (!ImGui::BeginTable(id, 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) return false;
        ImGui::TableSetupColumn("label", ImGuiTableColumnFlags_WidthStretch, 0.42F);
        ImGui::TableSetupColumn("value", ImGuiTableColumnFlags_WidthStretch, 0.58F);
        return true;
    }

    void Property(std::string_view label, std::string_view value, bool mono, ImU32 color) {
        ImGui::TableNextRow();
        ImGui::TableSetColumnIndex(0);
        if (skin::Active() && color == theme::Text) color = skin::P().text;
        ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? skin::P().dim : theme::Muted);
        ImGui::TextUnformatted(label.data(), label.data() + label.size());
        ImGui::PopStyleColor();
        ImGui::TableSetColumnIndex(1);
        const std::string_view shown = value.empty() ? std::string_view("—") : value;
        if (mono) {
            Mono(shown, color);
        } else {
            ImGui::PushStyleColor(ImGuiCol_Text, color);
            ImGui::PushTextWrapPos(0.0F);
            ImGui::TextUnformatted(shown.data(), shown.data() + shown.size());
            ImGui::PopTextWrapPos();
            ImGui::PopStyleColor();
        }
    }

    void EndProperties() { ImGui::EndTable(); }

    bool AppearanceSettings(bool familyControlled) {
        auto appearance = theme::CurrentAppearance();
        bool changed = false, commit = false;
        if (!familyControlled) {
            ImGui::TextUnformatted(localization::Text("Theme").c_str());
            ImGui::SetNextItemWidth(-1);
            const bool own = theme::OwnFamily();
            const auto shown = own ? localization::Text(theme::FamilyLabel(appearance.family))
                                   : std::format("{} ({})", localization::Text(theme::FollowLabel()), localization::Text(theme::FamilyLabel(appearance.family)));
            if (ImGui::BeginCombo("##theme", shown.c_str())) {
                if (ImGui::Selectable(localization::Text(theme::FollowLabel()).c_str(), !own) && own) {
                    theme::FollowGameStyle();
                    changed = true;
                }
                for (const auto& family : theme::Families) {
                    if (ImGui::Selectable(localization::Text(family.label).c_str(), own && family.family == appearance.family)) {
                        theme::SetFamily(family.family);
                        appearance.family = family.family;
                        changed = true;
                    }
                }
                ImGui::EndCombo();
            }
            Muted(localization::Text(theme::FamilyDescription(appearance.family)));
            if (Button(localization::Text("Use this theme for all Fusion windows").c_str(), true, {-1, 0})) theme::SetFamily(appearance.family, true);
            Tooltip(localization::Text("Every Fusion window follows it, including ones that had their own theme.").c_str());
        }
        const auto packPicker = [&](const char* label, std::string& choice, bool cursor) {
            const auto name = [&](std::string_view key) -> std::string {
                if (key == "theme") return localization::Text("Follow theme");
                if (key == "default") return cursor ? localization::Text("Mod default") : localization::Text("Font Awesome");
                if (key == "simple") return localization::Text("Simple");
                for (const auto& family : theme::Families)
                    if (family.pack == key) return std::string(family.label);
                return std::string(key);
            };
            ImGui::TextUnformatted(localization::Text(label).c_str());
            ImGui::SetNextItemWidth(-1);
            ImGui::PushID(label);
            const auto selectedName = name(choice);
            if (ImGui::BeginCombo("##pack", selectedName.c_str())) {
                const auto option = [&](std::string_view key) {
                    const auto optionName = name(key);
                    if (ImGui::Selectable(optionName.c_str(), choice == key)) {
                        choice = key;
                        changed = commit = true;
                    }
                };
                option("theme");
                option("default");
                if (cursor) option("simple");
                for (const auto& pack : art::Cursors)
                    if (pack.pack != "fo3" && icons::HasArt(pack.key)) option(pack.pack);
                ImGui::EndCombo();
            }
            ImGui::PopID();
        };
        packPicker("Cursor", appearance.cursor, true);
        packPicker("Icons", appearance.iconSet, false);
        const auto slider = [&](const char* label, float& value, float low, float high, float display, const char* format) {
            ImGui::TextUnformatted(label);
            float shown = value * display;
            if (SliderFloat(std::format("##{}", label).c_str(), shown, low * display, high * display, format)) {
                value = shown / display;
                changed = true;
            }
            commit |= ImGui::IsItemDeactivatedAfterEdit();
        };
        const auto backgroundOpacity = localization::Text("Background opacity");
        slider(backgroundOpacity.c_str(), appearance.backgroundOpacity, theme::MinBackgroundOpacity, 1.0F, 100.0F, "%.0f%%");
        {
            const bool custom = appearance.backgroundColor >= 0;
            ImGui::TextUnformatted(localization::Text("Background color").c_str());
            if (Switch(localization::Text("Custom color (off: each style's own)").c_str(), custom)) {
                appearance.backgroundColor = custom ? -1 : 0x101114;
                changed = commit = true;
            }
            if (appearance.backgroundColor >= 0) {
                const int packed = appearance.backgroundColor;
                std::array<float, 3> rgb{static_cast<float>(packed >> 16 & 0xFF) / 255.0F, static_cast<float>(packed >> 8 & 0xFF) / 255.0F,
                                         static_cast<float>(packed & 0xFF) / 255.0F};
                if (ColorChooser("backgroundColor", rgb, {16 / 255.0F, 17 / 255.0F, 20 / 255.0F}, false)) {
                    const auto byte = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0F, 1.0F) * 255.0F)); };
                    appearance.backgroundColor = byte(rgb[0]) << 16 | byte(rgb[1]) << 8 | byte(rgb[2]);
                    changed = true;
                    commit |= !ImGui::IsMouseDown(0);
                }
                commit |= ImGui::IsItemDeactivatedAfterEdit();
            }
        }
        const auto textSize = localization::Text("Text size"), tableTextSize = localization::Text("Table text size");
        slider(textSize.c_str(), appearance.textScale, theme::MinTextScale, theme::MaxTextScale, 100.0F, "%.0f%%");
        slider(tableTextSize.c_str(), appearance.tableTextSize, theme::MinTableTextSize, theme::MaxTableTextSize, 1.0F, "%.0f px");
        if (Button(localization::Text("Reset appearance").c_str(), true, {-1, 0})) {
            const auto family = appearance.family;
            appearance = theme::DefaultAppearance();
            appearance.family = family;
            changed = commit = true;
        }
        if (changed || commit) theme::SetAppearance(appearance, commit);
        return changed;
    }

    bool CrosshairPicker(std::string& choice) {
        bool changed = false;
        std::string label = choice == "theme" ? localization::Text("Follow theme") : choice == "none" ? localization::Text("None") : localization::Text("Unavailable (using theme)");
        for (const auto& entry : crosshairs::Entries())
            if (entry.key == choice) label = entry.game + " / " + localization::Text(entry.label);
        ImGui::TextUnformatted(localization::Text("Crosshair").c_str());
        ImGui::SetNextItemWidth(-1);
        if (ImGui::BeginCombo("##crosshair", label.c_str())) {
            for (const auto* option : {"theme", "none"}) {
                if (ImGui::Selectable((std::string_view(option) == "theme" ? localization::Text("Follow theme") : localization::Text("None")).c_str(), choice == option)) {
                    choice = option;
                    changed = true;
                }
            }
            for (const auto& entry : crosshairs::Entries()) {
                if (!crosshairs::Pickable(entry)) continue;
                ImGui::PushID(entry.key.c_str());
                if (ImGui::Selectable((entry.game + " / " + localization::Text(entry.label)).c_str(), entry.key == choice)) {
                    choice = entry.key;
                    changed = true;
                }
                Tooltip(entry.key.c_str());
                ImGui::PopID();
            }
            ImGui::EndCombo();
        }
        const auto pos = ImGui::GetCursorScreenPos();
        const ImVec2 size{ImGui::GetContentRegionAvail().x, theme::Px(58)};
        auto* list = ImGui::GetWindowDrawList();
        list->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, theme::Surface, theme::Round(4));
        if (!crosshairs::Draw(list, {pos.x + size.x / 2, pos.y + size.y / 2}, theme::Px(36), 0, choice) && choice != "none")
            { const auto message = localization::Text("No art installed for this selection"); list->AddText({pos.x + theme::Px(10), pos.y + theme::Px(18)}, theme::Muted, message.c_str()); }
        ImGui::Dummy(size);
        struct FolderState { std::string error; };
        auto& folderError = common::ContextSlot<FolderState>().error;
        if (Button(localization::Text("Open crosshair folder").c_str())) folderError = crosshairs::OpenDirectory() ? "" : localization::Text("Could not open the crosshair folder.");
        ImGui::SameLine();
        if (Button(localization::Text("Refresh").c_str())) crosshairs::Reload();
        Wrapped(localization::Text("Add/remove white transparent PNG or DDS files in a game folder, then Refresh. default.png overrides Follow theme."), theme::Muted);
        if (!folderError.empty()) Wrapped(folderError, theme::Warn);
        if (!crosshairs::Diagnostics().empty()) {
            Wrapped(localization::Format("Crosshair warnings ({})", crosshairs::Diagnostics().size()), theme::Warn);
            if (ImGui::IsItemHovered()) {
                ImGui::BeginTooltip();
                for (const auto& warning : crosshairs::Diagnostics()) ImGui::TextUnformatted(warning.c_str());
                ImGui::EndTooltip();
            }
        }
        return changed;
    }

    bool BeginAppWindow(const char* id, ImVec2 display, bool fullscreen, ImVec2 maxSize, ImVec2& size) {
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, theme::Translucent(theme::Scrim));
        size = display;
        if (!fullscreen) {
            size = {display.x * 0.92F, display.y * 0.90F};
            if (maxSize.x > 0) size.x = std::min(size.x, maxSize.x);
            if (maxSize.y > 0) size.y = std::min(size.y, maxSize.y);
            size = {std::floor(size.x), std::floor(size.y)};
        }
        ImGui::SetNextWindowPos({std::floor((display.x - size.x) / 2), std::floor((display.y - size.y) / 2)});
        ImGui::SetNextWindowSize(size);
        const auto& style = ImGui::GetStyle();
        const auto framed = FramedLook();
        const bool frame = framed != skin::Look::Themed;
        const ImU32 glass = ImGui::GetColorU32(ImGuiCol_WindowBg);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, fullscreen ? 0.0F : style.WindowRounding);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, fullscreen || frame ? 0.0F : style.WindowBorderSize);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        if (frame) ImGui::PushStyleColor(ImGuiCol_WindowBg, 0u);
        constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                               ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
        const bool open = ImGui::Begin(id, nullptr, flags);
        if (frame) {
            ImGui::PopStyleColor();
            DrawWindowFrame(framed, glass);
        }
        ImGui::PopStyleVar(4);
        return open;
    }

    bool FullscreenToggle(bool& fullscreen) {
        const bool shortcut = ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter, false);
        if (Icon("fullscreen", fullscreen ? icon::Compress : icon::Expand,
                 (fullscreen ? localization::Text("Exit full screen (Ctrl+Enter)") : localization::Text("Full screen (Ctrl+Enter)")).c_str()) ||
            shortcut) {
            fullscreen = !fullscreen;
            return true;
        }
        return false;
    }

    namespace {
        struct ResizableWindow {
            bool placed = false;
            ImVec2 display{};
            std::string saved;
        };

        std::unordered_map<std::string, ResizableWindow>& ResizableWindows() {
            static std::unordered_map<std::string, ResizableWindow> windows;
            return windows;
        }

        std::unordered_map<std::string, bool>& SidebarChoices() {
            static std::unordered_map<std::string, bool> choices;
            return choices;
        }

        bool& SidebarChoice(std::string_view saveName) {
            auto& choices = SidebarChoices();
            const std::string key(saveName);
            auto found = choices.find(key);
            if (found == choices.end()) found = choices.emplace(key, theme::SavedWindowFlag(saveName, "SidebarCompact")).first;
            return found->second;
        }

        void FadeDrawList(ImDrawList* list, float opacity) {
            for (auto& vertex : list->VtxBuffer) vertex.col = FadeColor(vertex.col, opacity);
        }

        void FadeTree(ImGuiWindow* window, float opacity) {
            FadeDrawList(window->DrawList, opacity);
            for (auto* child : window->DC.ChildWindows)
                if (child->Active) FadeTree(child, opacity);
        }
    }

    bool BeginResizableAppWindow(const char* id, std::string_view saveName, ImVec2 display, ImVec2 minSize, ImVec2 defaultSize,
                                 ImVec2& size) {
        ImGui::GetBackgroundDrawList()->AddRectFilled({0, 0}, display, theme::Translucent(theme::Scrim));
        auto& state = ResizableWindows()[std::string(saveName)];
        const ImVec2 minimum{std::min(minSize.x, display.x), std::min(minSize.y, display.y)};
        if (!state.placed || state.display.x != display.x || state.display.y != display.y) {
            layout::WindowRect rect;
            if (const auto stored = layout::ParseRect(state.placed ? state.saved : theme::SavedWindowText(saveName, "Rect"))) {
                rect = *stored;
            } else {
                rect.width = std::min(defaultSize.x, display.x * 0.92F);
                rect.height = std::min(defaultSize.y, display.y * 0.94F);
                rect.x = (display.x - rect.width) / 2;
                rect.y = (display.y - rect.height) / 2;
            }
            rect = layout::FitRect(rect, display.x, display.y, minimum.x, minimum.y);
            ImGui::SetNextWindowPos({std::floor(rect.x), std::floor(rect.y)});
            ImGui::SetNextWindowSize({std::floor(rect.width), std::floor(rect.height)});
            state.placed = true;
            state.display = display;
        }
        ImGui::SetNextWindowSizeConstraints(minimum, display);
        const auto& style = ImGui::GetStyle();
        const auto framed = FramedLook();
        const bool frame = framed != skin::Look::Themed;
        const ImU32 glass = ImGui::GetColorU32(ImGuiCol_WindowBg);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, frame ? 0.0F : style.WindowBorderSize);
        if (frame) ImGui::PushStyleColor(ImGuiCol_WindowBg, 0u);
        constexpr auto flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
                               ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus;
        const bool open = ImGui::Begin(id, nullptr, flags);
        if (frame) {
            ImGui::PopStyleColor();
            DrawWindowFrame(framed, glass);
        }
        ImGui::PopStyleVar(3);
        const auto pos = ImGui::GetWindowPos();
        size = ImGui::GetWindowSize();
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            auto text = layout::FormatRect({pos.x, pos.y, size.x, size.y});
            if (text != state.saved) {
                const bool first = state.saved.empty();
                state.saved = std::move(text);
                // The first frame only records where the window opened; a save waits for a real move or resize.
                if (!first) theme::SaveWindowText(saveName, "Rect", state.saved);
            }
        }
        return open;
    }

    bool QuickSettings(const char* id, QuickSettingsState& state, const std::function<void()>& rows, const char* tooltip, float width) {
        ImGui::PushID(id);
        // ImGui owns the popup's open state (outside clicks and Esc close it), and state.open only mirrors it. A cog click
        // while the popup is open already closed it on mouse-down, so its release must not reopen it.
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) state.openAtClick = state.open;
        if (Icon("cog", icon::Gear, tooltip, state.open) && !state.openAtClick) state.toggleRequested = true;
        if (state.toggleRequested && !ImGui::IsPopupOpen("##quick")) {
            state.toggleRequested = false;
            ImGui::OpenPopup("##quick");
        }
        const auto* viewport = ImGui::GetMainViewport();
        const float popoverWidth = std::min(theme::Px(width), viewport->WorkSize.x - theme::Px(16));
        PositionPopover("##quick", popoverWidth);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(16), theme::Px(14)});
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {theme::Px(8), theme::Px(8)});
        state.open = ImGui::BeginPopup("##quick", ImGuiWindowFlags_NoSavedSettings);
        if (state.open) {
            if (std::exchange(state.toggleRequested, false)) ImGui::CloseCurrentPopup();
            Title(localization::Text("Quick settings"));
            if (rows) {
                rows();
                ImGui::Separator();
            }
            // Fold only when the client's own rows come first; alone, Appearance is the whole popover.
            bool expanded = true;
            if (rows) {
                if (ImGui::IsWindowAppearing()) ImGui::SetNextItemOpen(theme::SavedWindowFlag("QuickSettings", "AppearanceOpen"));
                expanded = ImGui::CollapsingHeader(localization::Text("Appearance").c_str());
                if (ImGui::IsItemToggledOpen()) theme::SaveWindowFlag("QuickSettings", "AppearanceOpen", expanded);
            } else Heading(localization::Text("Appearance"));
            if (expanded) AppearanceSettings(state.familyControlled);
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopID();
        return state.open;
    }

    bool PeekButton(const char* id, Peek& peek) {
        const bool active = peek.Active();
        Icon(id, active ? icon::EyeSlash : icon::Eye,
             active ? localization::Text("Show the window (click)").c_str() : localization::Text("Peek through the window: click to toggle, hold to peek").c_str(), active);
        if (ImGui::IsItemActivated()) peek.Press();
        if (ImGui::IsItemDeactivated()) peek.Release(ImGui::GetIO().MouseDownDurationPrev[ImGuiMouseButton_Left]);
        return peek.Active();
    }

    void FadeWindow(const char* windowName, float opacity) {
        if (opacity >= 1.0F) return;
        if (auto* window = ImGui::FindWindowByName(windowName); window && window->Active) FadeTree(window, opacity);
        FadeDrawList(ImGui::GetBackgroundDrawList(), opacity);
    }

    TopBarEvents DrawSettingsWindow(const SettingsWindow& window) {
        TopBarEvents events;
        const auto family = theme::CurrentAppearance().family;
        const bool skinned = family != theme::Family::Modern;
        ImGui::PushFont(theme::CurrentFonts().body, theme::Px(theme::BodySize) * core::styles::FontEm(family, false) /
                                                        core::styles::FontEm(theme::Family::Fallout4, false));
        if (skinned) {
            skin::Begin(fo76::theme::MenuInk());
            skin::PushStyle();
        }
        ImVec2 size;
        if (BeginResizableAppWindow(window.id, window.saveName, window.display, window.minSize, window.defaultSize, size)) {
            const auto origin = ImGui::GetWindowPos();
            const auto panes = skin::LayOut(origin.x, origin.y, size.x, size.y, skin::S(1));
            const float gap = skin::S(skin::kPaneGap);
            auto* list = ImGui::GetWindowDrawList();
            const auto inner = [&](const char* id, const skin::Rc& pane) {
                ImGui::SetCursorScreenPos({pane.x0 + gap, pane.y0 + gap});
                ImGui::BeginChild(id, {pane.x1 - pane.x0 - gap * 2, pane.y1 - pane.y0 - gap * 2}, ImGuiChildFlags_NavFlattened);
            };
            if (skinned) {
                skin::SidePane(list, panes.list);
                skin::Pane(list, panes.page);
            }
            events = DrawTopBar(window.bar);
            if (skinned) {
                inner("##navigation", panes.list);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
                window.navigation();
                ImGui::PopStyleVar();
                ImGui::EndChild();
                inner("##body", panes.page);
            } else {
                ImGui::PushStyleColor(ImGuiCol_ChildBg, theme::Translucent(theme::Sidebar));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(14), theme::Px(20)});
                ImGui::BeginChild("##navigation", {std::min(theme::Px(kNavigationWidth), size.x * 0.3F), 0},
                                  ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
                ImGui::PopStyleVar();
                window.navigation();
                ImGui::EndChild();
                ImGui::PopStyleColor();
                list->AddLine({ImGui::GetItemRectMax().x, ImGui::GetItemRectMin().y}, ImGui::GetItemRectMax(), theme::Border);
                ImGui::SameLine(0, 0);
                ImGui::BeginChild("##body", {0, 0}, ImGuiChildFlags_NavFlattened);
            }
            // The page and the strip under it share one margin, as on Fusion Settings.
            ImGui::SetCursorPos({theme::Px(24), 0});
            ImGui::BeginChild("##inset", {-theme::Px(24), skinned ? -gap : -theme::Px(16)}, ImGuiChildFlags_NavFlattened);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0, theme::Px(20)});
            BeginSettingsPage("##page");
            ImGui::PopStyleVar();
            window.page();
            EndSettingsPage();
            ImGui::EndChild();
            ImGui::EndChild();
            if (skinned && window.closeKey) {
                const auto label = localization::Text("Close");
                KeyHint(list, std::floor(origin.x + (size.x - KeyHintWidth(window.closeKey, label)) / 2),
                        std::floor((panes.hintY0 + panes.hintY1) / 2), window.closeKey, label);
            }
        }
        ImGui::End();
        if (skinned) {
            skin::PopStyle();
            skin::End();
        }
        ImGui::PopFont();
        return events;
    }

    bool SidebarCompact(std::string_view saveName, float windowWidth) {
        return layout::EffectiveCompactSidebar(SidebarChoice(saveName), windowWidth / theme::Scale());
    }

    float SidebarWidth(bool compact) { return theme::Px(compact ? 60.0F : 236.0F); }

    int Sidebar(std::string_view saveName, std::span<const NavItem> items, int active, float windowWidth) {
        const auto& fonts = theme::CurrentFonts();
        bool& choice = SidebarChoice(saveName);
        const bool forced = layout::CompactSidebar(windowWidth / theme::Scale());
        const bool compact = choice || forced;
        auto* list = ImGui::GetWindowDrawList();

        const float width = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(compact ? std::floor((ImGui::GetWindowWidth() - ImGui::GetFrameHeight()) / 2) : theme::Px(14));
        if (Icon("burger", icon::Bars,
                 forced ? localization::Text("Labels come back when the window is wider").c_str() : compact ? localization::Text("Show page names").c_str() : localization::Text("Icons only").c_str())) {
            choice = !choice;
            theme::SaveWindowFlag(saveName, "SidebarCompact", choice);
        }
        ImGui::Dummy({0, theme::Px(4)});

        int clicked = -1;
        const char* group = nullptr;
        for (int i = 0; i < static_cast<int>(items.size()); ++i) {
            const auto& item = items[static_cast<std::size_t>(i)];
            if (item.group && (!group || std::strcmp(group, item.group) != 0)) {
                const bool first = group == nullptr;
                group = item.group;
                if (compact) {
                    ImGui::Dummy({0, theme::Px(first ? 2.0F : 6.0F)});
                    if (!first) {
                        const auto at = ImGui::GetCursorScreenPos();
                        list->AddLine({at.x + theme::Px(14), at.y}, {at.x + width - theme::Px(14), at.y}, theme::Border);
                        ImGui::Dummy({0, theme::Px(6)});
                    }
                } else {
                    ImGui::Dummy({0, theme::Px(first ? 2.0F : 8.0F)});
                    ImGui::SetCursorPosX(theme::Px(18));
                    FontScope heading(fonts.bold, 12);
                    ImGui::PushStyleColor(ImGuiCol_Text, theme::Faint);
                    ImGui::TextUnformatted(group);
                    ImGui::PopStyleColor();
                }
            }
            const bool selected = i == active;
            ImGui::PushID(item.id);
            const auto pos = ImGui::GetCursorScreenPos();
            const float height = RowHeight(34, 30);
            ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));
            if (ImGui::Selectable("##item", selected, ImGuiSelectableFlags_None, {width, height})) clicked = i;
            ImGui::PopStyleColor(3);
            const bool hovered = ImGui::IsItemHovered();
            const ImVec2 min{pos.x + theme::Px(8), pos.y}, max{pos.x + width - theme::Px(8), pos.y + height};
            if (selected) {
                Selection(list, min, max);
            } else if (hovered) {
                list->AddRectFilled(min, max, IM_COL32(255, 255, 255, 12), theme::Round(6));
            }
            const float textSize = theme::Px(theme::BodySize);
            const float y = pos.y + (height - textSize) / 2;
            const char* glyph = item.icon ? item.icon : "";
            if (compact) {
                Glyph(list, glyph, {(min.x + max.x) / 2, pos.y + height / 2}, textSize,
                      selected ? theme::SelectionText() : hovered ? theme::Text : theme::Faint);
                if (!item.count.empty()) {
                    const float countSize = theme::Px(10.0F);
                    const auto extent = fonts.body->CalcTextSizeA(countSize, FLT_MAX, 0, item.count.c_str());
                    if (extent.x <= (max.x - min.x) / 2 - theme::Px(2))
                        list->AddText(fonts.body, countSize, {max.x - theme::Px(3) - extent.x, min.y + theme::Px(2)},
                                      selected ? theme::SelectionText() : theme::Faint,
                                      item.count.c_str());
                }
                if (hovered) {
                    const auto tip = item.count.empty() ? std::string(item.label) : std::format("{}  ({})", item.label, item.count);
                    Tooltip(tip.c_str());
                }
            } else {
                Glyph(list, glyph, {min.x + theme::Px(20), pos.y + height / 2}, textSize,
                      selected ? theme::SelectionText() : theme::Faint);
                list->AddText(fonts.body, textSize, {min.x + theme::Px(40), y}, selected ? theme::SelectionText() : theme::Muted, item.label);
                if (!item.count.empty()) {
                    const float countSize = theme::Px(12.5F);
                    const auto extent = fonts.body->CalcTextSizeA(countSize, FLT_MAX, 0, item.count.c_str());
                    list->AddText(fonts.body, countSize, {max.x - theme::Px(10) - extent.x, pos.y + (height - countSize) / 2},
                                  selected ? theme::SelectionText() : theme::Faint,
                                  item.count.c_str());
                }
            }
            ImGui::PopID();
        }
        return clicked;
    }

    bool WindowLauncher(Client& self, std::string_view selfId) {
        const auto windows = InstalledWindows(selfId);
        if (windows.empty()) return false;
        if (Icon("windows", icon::Launch, localization::Text("Open another Fusion window").c_str())) {
            ImGui::OpenPopup("##windows");
        }
        bool switched = false;
        PositionPopover("##windows", std::min(theme::Px(236), ImGui::GetMainViewport()->WorkSize.x - theme::Px(16)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(8), theme::Px(8)});
        if (ImGui::BeginPopup("##windows")) {
            for (const auto* window : windows) {
                const auto label = std::format("{}  {}", window->glyph, window->label);
                if (ImGui::Selectable(label.c_str(), false, ImGuiSelectableFlags_None, {0, theme::Px(30)}))
                    switched = SwitchToWindow(self, window->id);
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar();
        return switched;
    }

    namespace {
        TopBarEvents DrawSkinTopBar(const TopBar& bar) {
            TopBarEvents events;
            auto* dl = ImGui::GetWindowDrawList();
            const auto origin = ImGui::GetCursorScreenPos();
            const float width = ImGui::GetContentRegionAvail().x;
            const auto panes = skin::LayOut(origin.x, origin.y, width, skin::S(skin::kTopBarH) * 2, skin::S(1));
            skin::Pane(dl, panes.title);
            skin::Pane(dl, panes.bar);
            const float cy = std::floor((panes.bar.y0 + panes.bar.y1) / 2), fh = ImGui::GetFrameHeight(), gap = skin::S(4);
            ImGui::BeginChild("##topBar", {width, panes.bar.y1 - panes.bar.y0}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
            float titleX0 = panes.title.x0;
            if (bar.leading) {
                ImGui::SetCursorScreenPos({panes.title.x0 + skin::S(skin::kPaneGap), cy - fh / 2});
                bar.leading();
                titleX0 = ImGui::GetItemRectMax().x;
            }
            skin::Words(dl, std::floor((titleX0 + panes.title.x1) / 2), cy, skin::kTitleSize, skin::Caps(bar.title), skin::P().accent, true,
                        skin::Al::Centre, skin::kTitleSpacing);

            const bool launcher = bar.launcherSelf && !InstalledWindows(bar.launcherId).empty();
            const int icons = (bar.quick ? 1 : 0) + (launcher ? 1 : 0) + (bar.fullscreen ? 1 : 0) + (bar.closeTooltip ? 1 : 0);
            float right = panes.bar.x1 - skin::S(skin::kBarRight) - bar.actionsWidth - fh * icons - gap * std::max(0, icons - 1);
            if (bar.actionsWidth > 0 && icons > 0) right -= gap;
            const float clusterX = right;
            if (!bar.version.empty()) {
                right -= skin::S(skin::kSearchToDev) + skin::TextW(skin::kTextSize, bar.version, false);
                skin::Words(dl, right, cy, skin::kTextSize, bar.version, skin::P().dim, false);
            }
            if (bar.search) {
                const float after = bar.afterSearch ? bar.afterSearchWidth + skin::S(10) : 0.0F;
                const float x0 = panes.bar.x0 + skin::S(skin::kSearchLeft);
                const float searchWidth = std::max(skin::S(140), right - skin::S(skin::kSearchToDev) - after - x0);
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                                    {ImGui::GetStyle().FramePadding.x, std::max(0.0F, (skin::S(skin::kSearchH) - ImGui::GetFontSize()) / 2)});
                ImGui::SetCursorScreenPos({x0, cy - skin::S(skin::kSearchH) / 2});
                if (bar.focusSearch) ImGui::SetKeyboardFocusHere();
                events.searchChanged = Search("##search", bar.search, bar.searchSize, bar.searchHint, searchWidth);
                events.searchId = ImGui::GetItemID();
                ImGui::PopStyleVar();
                if (bar.afterSearch) {
                    ImGui::SetCursorScreenPos({x0 + searchWidth + skin::S(10), cy - fh / 2});
                    bar.afterSearch();
                }
            }
            ImGui::SetCursorScreenPos({clusterX, cy - fh / 2});
            bool first = true;
            const auto next = [&] {
                if (!first) ImGui::SameLine(0, gap);
                first = false;
            };
            if (bar.actions) {
                next();
                bar.actions();
            }
            if (bar.quick) {
                next();
                QuickSettings("quickSettings", *bar.quick, bar.quickRows, bar.quickTooltip, bar.quickWidth);
            }
            if (launcher) {
                next();
                events.switchedWindow = WindowLauncher(*bar.launcherSelf, bar.launcherId);
            }
            if (bar.fullscreen) {
                next();
                events.fullscreenToggled = FullscreenToggle(*bar.fullscreen);
            }
            if (bar.closeTooltip) {
                next();
                events.close = IconTinted("close", icon::Close, bar.closeTooltip, false, true, skin::Active() ? skin::P().red : theme::Error);
            }
            ImGui::EndChild();
            ImGui::SetCursorScreenPos({origin.x, panes.bar.y1 + skin::S(skin::kPaneGap)});
            return events;
        }
    }

    TopBarEvents DrawTopBar(const TopBar& bar) {
        if (skin::Active()) return DrawSkinTopBar(bar);
        TopBarEvents events;
        auto* list = ImGui::GetWindowDrawList();
        const auto origin = ImGui::GetCursorScreenPos();
        const float width = ImGui::GetContentRegionAvail().x, height = theme::Px(kTopBarHeight);
        ImGui::BeginChild("##topBar", {0, height}, ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoScrollbar);
        const float rowY = (height - ImGui::GetFrameHeight()) / 2;
        const float gap = theme::Px(4);

        ImGui::SetCursorPos({theme::Px(bar.leading ? 14 : 20), rowY});
        if (bar.leading) {
            bar.leading();
            ImGui::SameLine(0, theme::Px(8));
        }
        ImGui::BeginGroup();
        {
            FontScope bold(theme::CurrentFonts().bold, 19);
            if (bar.glyph) {
                ImGui::PushStyleColor(ImGuiCol_Text, theme::Accent);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(bar.glyph);
                ImGui::PopStyleColor();
                ImGui::SameLine(0, theme::Px(10));
            }
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted(bar.title);
        }
        if (!bar.version.empty()) {
            ImGui::SameLine(0, theme::Px(8));
            ImGui::AlignTextToFramePadding();
            Muted(bar.version);
        }
        ImGui::EndGroup();
        const float titleEnd = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;

        const bool launcher = bar.launcherSelf && !InstalledWindows(bar.launcherId).empty();
        const int icons = (bar.quick ? 1 : 0) + (launcher ? 1 : 0) + (bar.fullscreen ? 1 : 0) + (bar.closeTooltip ? 1 : 0);
        float rightWidth = bar.actionsWidth + ImGui::GetFrameHeight() * icons + gap * std::max(0, icons - 1);
        if (bar.actionsWidth > 0 && icons > 0) rightWidth += theme::Px(6);
        const float right = width - theme::Px(18) - rightWidth;

        if (bar.search) {
            const float sideGap = theme::Px(16);
            const float after = bar.afterSearch ? bar.afterSearchWidth + theme::Px(10) : 0.0F;
            const float searchWidth = layout::SearchWidth(right - titleEnd - after, sideGap * 2, theme::Px(520), theme::Px(140));
            const float centred = (width - searchWidth - after) / 2;
            ImGui::SameLine();
            ImGui::SetCursorPos({std::clamp(centred, titleEnd + sideGap, std::max(titleEnd + sideGap, right - sideGap - searchWidth - after)), rowY});
            if (bar.focusSearch) ImGui::SetKeyboardFocusHere();
            events.searchChanged = Search("##search", bar.search, bar.searchSize, bar.searchHint, searchWidth);
            events.searchId = ImGui::GetItemID();
            if (bar.afterSearch) {
                ImGui::SameLine(0, theme::Px(10));
                bar.afterSearch();
            }
        }

        ImGui::SameLine();
        ImGui::SetCursorPos({right, rowY});
        bool first = true;
        const auto next = [&](float spacing) {
            if (!first) ImGui::SameLine(0, spacing);
            first = false;
        };
        if (bar.actions) {
            next(gap);
            bar.actions();
        }
        if (bar.quick) {
            next(bar.actions ? theme::Px(6) : gap);
            QuickSettings("quickSettings", *bar.quick, bar.quickRows, bar.quickTooltip, bar.quickWidth);
        }
        if (launcher) {
            next(gap);
            events.switchedWindow = WindowLauncher(*bar.launcherSelf, bar.launcherId);
        }
        if (bar.fullscreen) {
            next(gap);
            events.fullscreenToggled = FullscreenToggle(*bar.fullscreen);
        }
        if (bar.closeTooltip) {
            next(gap);
            events.close = IconTinted("close", icon::Close, bar.closeTooltip, false, true, skin::Active() ? skin::P().red : theme::Error);
        }
        ImGui::EndChild();
        list->AddLine({origin.x, origin.y + height}, {origin.x + width, origin.y + height}, theme::Border);
        ImGui::SetCursorScreenPos({origin.x, origin.y + height});
        return events;
    }

    TableEvents Table(const char* id, std::span<const Column> columns, const nlohmann::json& rows, TableState& table,
                      const char* rowKey, float trailingWidth, const std::function<void(const nlohmann::json&, int)>& trailing,
                      float height) {
        TableEvents events;
        const int count = static_cast<int>(columns.size()) + (trailing ? 1 : 0);
        constexpr auto flags = ImGuiTableFlags_Sortable | ImGuiTableFlags_Resizable | ImGuiTableFlags_RowBg |
                               ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_BordersOuterH |
                               ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings | ImGuiTableFlags_PadOuterX;
        if (!ImGui::BeginTable(id, count, flags, {0, height})) return events;
        ImGui::TableSetupScrollFreeze(0, 1);
        for (int i = 0; i < static_cast<int>(columns.size()); ++i) {
            const auto& column = columns[static_cast<std::size_t>(i)];
            ImGuiTableColumnFlags columnFlags = column.width > 0 ? ImGuiTableColumnFlags_WidthFixed : ImGuiTableColumnFlags_WidthStretch;
            if (!column.sortable) columnFlags |= ImGuiTableColumnFlags_NoSort;
            if (column.sortable && table.sortKey == column.key) {
                columnFlags |= ImGuiTableColumnFlags_DefaultSort;
                if (!table.ascending) columnFlags |= ImGuiTableColumnFlags_PreferSortDescending;
            }
            ImGui::TableSetupColumn(localization::Text(column.label).c_str(), columnFlags, column.width > 0 ? theme::Px(column.width) : column.mono ? 0.7F : 1.3F);
        }
        if (trailing)
            ImGui::TableSetupColumn("##actions", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort | ImGuiTableColumnFlags_NoResize,
                                    theme::Px(trailingWidth));
        const float textSize = theme::TableTextSize();
        const float monoSize = textSize * theme::MonoSize / theme::BodySize;
        {
            FontScope font(theme::CurrentFonts().bold, textSize * theme::SmallSize / theme::BodySize);
            ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? skin::P().text : theme::Muted);
            ImGui::PushStyleColor(ImGuiCol_TableHeaderBg, skin::Active() ? skin::P().headBar : ImGui::GetColorU32(ImGuiCol_TableHeaderBg));
            ImGui::TableHeadersRow();
            ImGui::PopStyleColor(2);
        }

        if (auto* specs = ImGui::TableGetSortSpecs(); specs && specs->SpecsDirty) {
            if (specs->SpecsCount > 0) {
                const auto& spec = specs->Specs[0];
                const auto& column = columns[static_cast<std::size_t>(spec.ColumnIndex)];
                const bool ascending = spec.SortDirection != ImGuiSortDirection_Descending;
                if (table.sortKey != column.key || table.ascending != ascending) {
                    table.sortKey = column.key;
                    table.ascending = ascending;
                    events.sortChanged = true;
                }
            }
            specs->SpecsDirty = false;
        }

        ImGui::PushFont(theme::CurrentFonts().body, theme::Px(textSize));  // popped before EndTable: rows live in the table's child
        const float rowHeight = ImGui::GetTextLineHeight() + theme::Px(10);
        int index = 0;
        static const nlohmann::json kNoRows = nlohmann::json::array();
        for (const auto& row : rows.is_array() ? rows : kNoRows) {
            ImGui::TableNextRow(ImGuiTableRowFlags_None, rowHeight);
            ImGui::PushID(index);
            const auto key = Str(row, rowKey);
            const bool selected = !key.empty() && key == table.selected;
            for (int c = 0; c < static_cast<int>(columns.size()); ++c) {
                const auto& column = columns[static_cast<std::size_t>(c)];
                ImGui::TableSetColumnIndex(c);
                auto text = column.text ? column.text(row) : Str(row, column.key, "—");
                if (c == 0) {
                    ImGui::AlignTextToFramePadding();
                    const auto label = std::format("{}##row", text.empty() ? "(unnamed)" : text);
                    // The Selectable only covers the cell content rect (inside CellPadding), so its own
                    // highlight left bands at the row's top and bottom; the row background fills the row.
                    const bool skinned = skin::Active();
                    const ImU32 selectedColor = skinned ? (skin::Fo4() ? skin::P().sel : skin::P().faint) : ImGui::GetColorU32(ImGuiCol_Header);
                    const ImU32 hoveredColor = skinned ? (skin::Fo4() ? skin::P().faint : skin::P().cardBg) : ImGui::GetColorU32(ImGuiCol_HeaderHovered);
                    const ImU32 activeColor = skinned ? selectedColor : ImGui::GetColorU32(ImGuiCol_HeaderActive);
                    ImGui::PushStyleColor(ImGuiCol_Header, 0u);
                    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, 0u);
                    ImGui::PushStyleColor(ImGuiCol_HeaderActive, 0u);
                    const bool pressed = ImGui::Selectable(label.c_str(), selected,
                                                           ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap |
                                                               ImGuiSelectableFlags_AllowDoubleClick,
                                                           {0, rowHeight - ImGui::GetStyle().CellPadding.y * 2});
                    ImGui::PopStyleColor(3);
                    const bool navFocused = ImGui::IsItemFocused() && GImGui->NavCursorVisible;
                    if (ImGui::IsItemActive()) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, activeColor);
                    else if (ImGui::IsItemHovered() || navFocused) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, hoveredColor);
                    else if (selected) ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, selectedColor);
                    // Controller / keyboard: the focused row is the selection (details follow the D-pad); A / Enter on it is the double click.
                    if (navFocused && !key.empty() && key != table.selected) {
                        table.selected = key;
                        events.clicked = index;
                    }
                    if (pressed) {
                        table.selected = key;
                        events.clicked = index;
                        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) || GImGui->NavActivatePressedId == ImGui::GetItemID())
                            events.activated = index;
                    }
                    if (ImGui::IsItemHovered() && ImGui::GetCurrentContext()->HoveredIdTimer > 0.6F) {
                        if (ImGui::CalcTextSize(text.c_str()).x > ImGui::GetColumnWidth()) Tooltip(text.c_str());
                    }
                    continue;
                }
                ImGui::AlignTextToFramePadding();
                if (column.mono) {
                    FontScope mono(theme::CurrentFonts().mono, monoSize);
                    ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? (text == "—" ? skin::P().dim : skin::P().text)
                                                                         : text == "—" ? theme::Faint : theme::Muted);
                    ImGui::TextUnformatted(text.c_str());
                    ImGui::PopStyleColor();
                } else {
                    ImGui::PushStyleColor(ImGuiCol_Text, skin::Active() ? (text == "—" ? skin::P().dim : skin::P().text)
                                                                         : text == "—" ? theme::Faint : theme::Text);
                    ImGui::TextUnformatted(text.c_str());
                    ImGui::PopStyleColor();
                }
            }
            if (trailing) {
                ImGui::TableSetColumnIndex(static_cast<int>(columns.size()));
                trailing(row, index);
            }
            ImGui::PopID();
            ++index;
        }
        ImGui::PopFont();
        ImGui::EndTable();
        return events;
    }
}
