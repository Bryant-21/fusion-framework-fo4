#include "core/UiColorFiles.h"
#include "fusionui/Common.h"
#include "fusionui/Paths.h"
#include "fusionui/UiColors.h"
#include "fusionui/modern/Widgets.h"
#include "fusionui/screens/ColorPicker.h"
#include "fusionui/screens/HudPalette.h"
#include "kit/Localization.h"

#include <spdlog/spdlog.h>

#include <set>

namespace fusionui::uicolors {
    namespace {
        using localization::Text;
        using localization::Format;
        namespace theme = modern::theme;
        namespace w = modern::w;

        constexpr ImU32 kRgb = ~IM_COL32_A_MASK;
        constexpr ImU32 kDark = IM_COL32(13, 18, 16, 255);

        struct RoleText {
            const char *name, *help;
        };
        constexpr std::array<RoleText, kRoles> kRoleTexts{{
            {"Main", "Text, icons and lines. Automatic follows your HUD color."},
            {"Highlight", "Selected rows and buttons. Replaces the highlight color setting."},
            {"Background", "Panels and menus. Replaces each window's background color and opacity."},
            {"Health", "Your health bar."},
            {"AP", "Your action points bar."},
            {"Rads", "Radiation on your health bar."},
            {"Enemy", "Enemy health bars, names and markers. Wins over Colorblind."},
            {"Friendly", "Your team and its markers. Wins over Colorblind, but not over a team color you set yourself."},
            {"Warning", "Stealing, low health, crippled limbs and explosives. Wins over Colorblind."},
        }};

        // About what Automatic draws: where a color starts when it is first picked.
        ImU32 AutomaticInk(Role role) {
            const auto palette = screens::hud::Recolored({}, colorblind::Current());
            switch (role) {
            case Role::Background: return (kDark & kRgb) | static_cast<ImU32>(kPlainOpacity * 255 + 0.5F) << IM_COL32_A_SHIFT;
            case Role::Rads:
            case Role::Enemy:
            case Role::Warning: return palette.hostile;
            case Role::Friendly: return palette.friendly;
            default: return common::HudColor() | IM_COL32_A_MASK;
            }
        }

        std::filesystem::path Folder() { return AssetDir() / "ColorSchemes"; }

        // The settings window is the only one that draws it, on the render thread.
        struct State {
            std::optional<Scheme> draft;  // shown, saved once the player lets go
            double saveAt = 0;
            std::size_t role = 0;  // the one the picker has open
            screens::ColorPickerState picker;
            std::vector<files::Entry> saved;
            std::string selected, error;
            std::array<char, 41> name{};
            int frame = -2;
        };
        State state;

        void Reload() {
            static std::set<std::string> logged;
            state.saved = files::List(Folder(), [](std::string_view name, std::string_view why) {
                if (logged.insert(std::string(name)).second) spdlog::warn("color scheme {}: skipped, {}", name, why);
            });
            if (std::ranges::find(state.saved, state.selected, &files::Entry::name) == state.saved.end()) state.selected.clear();
        }

        void Change(const Scheme& scheme) {
            state.draft = scheme;
            state.saveAt = ImGui::GetTime() + 0.3;
            Preview(scheme);
        }

        void Apply(const Scheme& scheme) {
            state.draft.reset();
            Save(scheme);
        }

        void Picker(Scheme scheme, ImVec2 place) {
            std::vector<std::uint32_t> swatches;
            for (const auto color : {common::HudColor(), scheme[0], scheme[1], scheme[2], scheme[3], scheme[4], scheme[5], scheme[6], scheme[7], scheme[8]})
                if (color && std::ranges::find(swatches, color & kRgb) == swatches.end()) swatches.push_back(color & kRgb);
            if (!screens::ColorPopup("picker", state.picker, swatches, place, theme::Px(1.2F))) return;
            auto& color = scheme[state.role];
            color = state.picker.Color() | (static_cast<Role>(state.role) == Role::Background ? color & IM_COL32_A_MASK : IM_COL32_A_MASK);
            Change(scheme);
        }

        void Rows(Scheme scheme) {
            const float labelX = theme::Px(44), modeX = labelX + theme::Px(150);
            const auto top = ImGui::GetCursorScreenPos();
            bool openPicker = false;
            for (std::size_t i = 0; i < kRoles; ++i) {
                const auto role = static_cast<Role>(i);
                ImGui::PushID(static_cast<int>(i));
                const auto left = ImGui::GetCursorPosX();
                const float side = ImGui::GetFrameHeight();
                const auto shown = ImGui::ColorConvertU32ToFloat4((scheme[i] ? scheme[i] : AutomaticInk(role)) | IM_COL32_A_MASK);
                const auto pick = [&] {
                    if (!scheme[i]) {
                        scheme[i] = AutomaticInk(role);
                        Change(scheme);
                    }
                    state.role = i;
                    state.picker = screens::ColorPickerState::Open(scheme[i] & kRgb);
                    openPicker = true;
                };
                if (ImGui::ColorButton("##swatch", shown, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop, {side, side})) pick();
                ImGui::GetWindowDrawList()->AddRect(ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), theme::Muted);
                ImGui::SameLine(left + labelX);
                ImGui::AlignTextToFramePadding();
                ImGui::TextUnformatted(Text(kRoleTexts[i].name).c_str());
                w::Tooltip(Text(kRoleTexts[i].help).c_str());
                ImGui::SameLine(left + modeX);
                static constexpr const char* modes[]{"Automatic", "Custom"};
                if (const int mode = w::Segmented("##mode", modes, scheme[i] ? 1 : 0); mode == 0 && scheme[i]) {
                    scheme[i] = 0;
                    Change(scheme);
                } else if (mode == 1) {
                    pick();
                }
                if (role == Role::Background && scheme[i]) {
                    ImGui::SetCursorPosX(left + labelX);
                    ImGui::AlignTextToFramePadding();
                    ImGui::TextUnformatted(Text("Opacity").c_str());
                    ImGui::SameLine(left + modeX);
                    int percent = static_cast<int>(static_cast<float>(scheme[i] >> IM_COL32_A_SHIFT & 0xFF) / 2.55F + 0.5F);
                    ImGui::SetNextItemWidth(theme::Px(300));
                    if (w::SliderInt("##opacity", percent, 5, 100, "%d%%")) {
                        scheme[i] = (scheme[i] & kRgb) | static_cast<ImU32>(static_cast<float>(percent) * 2.55F + 0.5F) << IM_COL32_A_SHIFT;
                        Change(scheme);
                    }
                }
                ImGui::PopID();
            }
            if (openPicker) ImGui::OpenPopup("picker");
            Picker(scheme, {top.x + modeX + theme::Px(320), top.y});
        }

        void Readability(const Scheme& scheme) {
            const auto color = [&](Role role) { return scheme[static_cast<std::size_t>(role)]; };
            const ImU32 text = color(Role::Main), background = color(Role::Background);
            constexpr float kReadable = 3.0F;
            if ((text || background) && Contrast(text ? text : common::HudColor(), background ? background : kDark) < kReadable)
                w::Callout(Text("Main is hard to read on this background. Make one lighter or the other darker."), w::Tone::Warn);
        }

        template <class Action>
        void Confirm(const char* id, const std::string& title, const std::string& text, const std::string& yes, Action&& action) {
            if (!w::BeginConfirm(id, title, text)) return;
            if (w::Danger(yes.c_str())) {
                action();
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine(0, theme::Px(8));
            if (w::Button(Text("Cancel").c_str())) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }

        void Files(const Scheme& scheme) {
            w::Heading(Text("Saved color schemes"));
            w::Muted(Text("Share a scheme by copying its file from Data/F4SE/Plugins/FusionUI/ColorSchemes. Drop in one from someone else to use it here."));
            const float width = std::min(ImGui::GetContentRegionAvail().x, theme::Px(480));
            ImGui::SetNextItemWidth(width);
            const auto none = Text(state.saved.empty() ? "No saved schemes yet" : "Saved color schemes");
            if (ImGui::BeginCombo("##schemes", state.selected.empty() ? none.c_str() : state.selected.c_str())) {
                for (const auto& entry : state.saved)
                    if (ImGui::Selectable(entry.name.c_str(), entry.name == state.selected)) {
                        state.selected = entry.name;
                        state.name = {};
                        entry.name.copy(state.name.data(), state.name.size() - 1);
                        state.error.clear();
                    }
                ImGui::EndCombo();
            }
            const bool chosen = !state.selected.empty();
            if (w::Primary(Text("Load").c_str(), chosen))
                if (const auto found = std::ranges::find(state.saved, state.selected, &files::Entry::name); found != state.saved.end()) Apply(found->scheme);
            ImGui::SameLine(0, theme::Px(8));
            if (w::Button(Text("Delete").c_str(), chosen)) ImGui::OpenPopup("delete");
            ImGui::SameLine(0, theme::Px(8));
            if (w::Button(Text("Reset to Automatic").c_str())) ImGui::OpenPopup("reset");

            ImGui::SetNextItemWidth(width);
            ImGui::InputTextWithHint("##name", Text("Scheme name").c_str(), state.name.data(), state.name.size());
            const std::string name(state.name.data());
            const auto failed = Text("The scheme could not be saved, renamed or deleted.");
            const auto save = [&] {
                state.error = files::Write(Folder(), name, scheme) ? "" : failed;
                if (state.error.empty()) state.selected = name;
                Reload();
            };
            const bool valid = files::ValidName(name);
            if (w::Button(Text("Save as").c_str(), valid)) {
                if (std::ranges::find(state.saved, name, &files::Entry::name) != state.saved.end()) ImGui::OpenPopup("replace");
                else save();
            }
            ImGui::SameLine(0, theme::Px(8));
            if (w::Button(Text("Rename").c_str(), valid && chosen && name != state.selected)) {
                state.error = files::Rename(Folder(), state.selected, name) ? "" : failed;
                if (state.error.empty()) state.selected = name;
                Reload();
            }
            if (!state.error.empty()) w::Callout(state.error, w::Tone::Error);

            Confirm("replace", Format("Replace {}?", name), Text("The saved colors are replaced by the ones above."), Text("Replace"), save);
            Confirm("delete", Format("Delete {}?", state.selected), Text("The colors you see now stay."), Text("Delete"), [&] {
                state.error = files::Remove(Folder(), state.selected) ? "" : failed;
                Reload();
            });
            Confirm("reset", Text("Reset every color?"), Text("All nine colors go back to Automatic. Your saved schemes stay."), Text("Reset"), [] { Apply({}); });
        }
    }

    void Editor() {
        ImGui::PushID("uicolors");
        const int frame = ImGui::GetFrameCount();
        if (frame != state.frame + 1) Reload();
        state.frame = frame;
        Rows(state.draft ? *state.draft : Saved());
        const auto scheme = state.draft ? *state.draft : Saved();
        Readability(scheme);
        Files(scheme);
        if (state.draft && ImGui::GetTime() >= state.saveAt && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) Apply(*state.draft);
        ImGui::PopID();
    }
}
