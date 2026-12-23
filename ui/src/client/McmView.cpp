#include "client/McmView.h"
#include "kit/Localization.h"
#include "fusionui/modern/Theme.h"
#include "fusionui/modern/Widgets.h"

#include <Windows.h>
#include <imgui_internal.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <format>

namespace fusionui::mcm {
    namespace {
        double Number(const Json& value) {
            return value.is_number() ? value.get<double>() : value.is_boolean() && value.get<bool>() ? 1.0 : 0.0;
        }
        std::string Caption(const Json& value) { return value.is_string() ? value.get<std::string>() : value.dump(); }
        keys::Chord ReadChord(const Json& value) {
            keys::Chord chord;
            if (value.is_array() && value.size() == 2 && value[0].is_number() && value[1].is_number())
                chord = {value[0].get<int>(), value[1].get<int>()};
            else if (value.is_number()) chord.key = value.get<int>();
            else if (value.is_string()) ::sscanf_s(value.get<std::string>().c_str(), "%d,%d", &chord.key, &chord.modifiers);
            return chord;
        }
    }
    bool View::Navigation(const Menu& menu, std::size_t& page) {
        bool changed{};
        if (menu.pages.size() < 2) return false;
        for (std::size_t i = 0; i < menu.pages.size(); ++i) {
            const auto& label = menu.pages[i].name;
            const char* glyph = i == 0 ? modern::icon::Layers : modern::icon::Note;
            if (label == "Hotkeys") glyph = modern::icon::Keyboard;
            else if (label == "About") glyph = modern::icon::Info;
            ImGui::PushID(static_cast<int>(i));
            if (modern::w::NavigationItem("##page", localization::Text(label).c_str(), glyph, page == i)) { page = i; changed = true; }
            ImGui::PopID();
        }
        return changed;
    }

    void View::Draw(const Menu& menu, std::size_t pageIndex, const Submit& submit, const keys::Editing* editing) {
        namespace theme = modern::theme;
        namespace w = modern::w;
        if (pageIndex >= menu.pages.size()) return;
        const auto& page = menu.pages[pageIndex];
        const auto identity = menu.mod + ":" + std::to_string(pageIndex);
        if (page_ != identity) { page_ = identity; buffers_.clear(); edits_.clear(); chords_.Cancel(); }
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {theme::Px(28), theme::Px(24)});
        ImGui::BeginChild("##mcmPage", {0, 0}, ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened);
        ImGui::PopStyleVar();
        w::Title(menu.name.c_str());
        ImGui::TextDisabled("%s", localization::Text(page.name).c_str());
        ImGui::Spacing();
        if (!page.error.empty()) {
            auto problem = page.error;
            constexpr std::string_view prefix = "Missing plugins: ";
            constexpr std::string_view suffix = " Requires a newer MCM API.";
            if (problem.starts_with(prefix)) problem.replace(0, prefix.size(), localization::Text("Missing plugins:") + " ");
            if (problem.ends_with(suffix)) problem.replace(problem.size() - suffix.size(), suffix.size(), " " + localization::Text("Requires a newer MCM API."));
            ImGui::TextWrapped("%s", problem.c_str());
        }
        for (std::size_t index = 0; index < page.rows.size(); ++index) {
            const auto& row = page.rows[index];
            if (!row.visible) continue;
            ImGui::PushID(static_cast<int>(index));
            const auto type = row.definition.value("type", "text");
            const auto& options = row.definition.at("valueOptions");
            const auto numericValue = [&] (double value) -> Json {
                const auto source = options.value("sourceType", "");
                if (source == "ModSettingInt" || source == "PropertyValueInt") return static_cast<int>(value);
                return value;
            };
            const bool named = type == "switcher" || type == "slider" || type == "stepper" || type == "dropdown" || type == "dropdownFiles" || type == "textinput" ||
                               type == "textinputInt" || type == "textinputFloat" || type == "hotkey" || type == "keyinput";
            ImGui::BeginDisabled(!row.error.empty() || row.definition.value("disabled", false));
            if (named) w::BeginRow(row.text);
            if (type == "section") {
                ImGui::Spacing();
                w::Heading(row.text.c_str());
            } else if (type == "spacer") ImGui::Dummy({0, theme::Px(16)});
            else if (type == "text") ImGui::TextWrapped("%s", row.text.c_str());
            else if (type == "button") {
                if (w::Button(row.text.c_str())) submit(index, row.value);
            } else if (type == "switcher") {
                const bool value = Number(row.value) != 0;
                if (w::Switch("##value", value)) submit(index, !value);
            } else if (type == "slider" || ((type == "textinputInt" || type == "textinputFloat") &&
                                            options.contains("min") && options.contains("max"))) {
                float value = static_cast<float>(Number(edits_.contains(static_cast<int>(index)) ? edits_[static_cast<int>(index)] : row.value));
                const float low = options.value("min", 0.0F), high = options.value("max", 1.0F), step = options.value("step", 0.0F);
                if (w::SliderFloat("##value", value, low, std::max(low, high), step >= 1 ? "%.0f" : "%.2f")) edits_[static_cast<int>(index)] = value;
                if (ImGui::IsItemDeactivatedAfterEdit()) {
                    if (step > 0) value = std::clamp(low + std::round((value - low) / step) * step, low, std::max(low, high));
                    submit(index, numericValue(value));
                    edits_.erase(static_cast<int>(index));
                }
            } else if (type == "stepper" || type == "dropdown" || type == "dropdownFiles") {
                int chosen = static_cast<int>(Number(row.value));
                if (type == "dropdownFiles" && row.value.is_string()) {
                    const auto found = std::ranges::find(row.options, row.value);
                    chosen = found == row.options.end() ? 0 : static_cast<int>(std::distance(row.options.begin(), found));
                }
                const auto selected = chosen >= 0 && chosen < static_cast<int>(row.options.size()) ? Caption(row.options[chosen]) : localization::Text("Select...");
                ImGui::SetNextItemWidth(-1);
                if (ImGui::BeginCombo("##value", selected.c_str())) {
                    for (std::size_t i = 0; i < row.options.size(); ++i) {
                        ImGui::PushID(static_cast<int>(i));
                        if (ImGui::Selectable(Caption(row.options[i]).c_str(), static_cast<int>(i) == chosen))
                            submit(index, type == "dropdownFiles" ? row.options[i] : Json(i));
                        ImGui::PopID();
                    }
                    ImGui::EndCombo();
                }
            } else if (type == "textinputInt" || type == "textinputFloat") {
                ImGui::SetNextItemWidth(-1);
                if (type == "textinputInt") {
                    int value = static_cast<int>(Number(edits_.contains(static_cast<int>(index)) ? edits_[static_cast<int>(index)] : row.value));
                    if (ImGui::InputInt("##value", &value)) edits_[static_cast<int>(index)] = value;
                    if (ImGui::IsItemDeactivatedAfterEdit()) { submit(index, value); edits_.erase(static_cast<int>(index)); }
                } else {
                    float value = static_cast<float>(Number(edits_.contains(static_cast<int>(index)) ? edits_[static_cast<int>(index)] : row.value));
                    if (ImGui::InputFloat("##value", &value)) edits_[static_cast<int>(index)] = value;
                    if (ImGui::IsItemDeactivatedAfterEdit()) { submit(index, value); edits_.erase(static_cast<int>(index)); }
                }
            } else if (type == "textinput") {
                auto& buffer = buffers_[static_cast<int>(index)];
                const auto value = row.value.is_string() ? row.value.get<std::string>() : "";
                if (GImGui->ActiveId != ImGui::GetID("##value")) std::snprintf(buffer.data(), buffer.size(), "%s", value.c_str());
                ImGui::SetNextItemWidth(-1);
                const bool enter = ImGui::InputText("##value", buffer.data(), buffer.size(), ImGuiInputTextFlags_EnterReturnsTrue);
                if (enter || ImGui::IsItemDeactivatedAfterEdit()) submit(index, std::string(buffer.data()));
            } else if (type == "hotkey" || type == "keyinput") {
                const keys::Binding self{row.definition.value("id", ""), row.text, "MCM / " + row.definition.value("modName", page.mod), 0, 0, true};
                if (const auto chord = chords_.Draw(ReadChord(row.value), self, editing))
                    submit(index, type == "hotkey" ? Json::array({chord->key, chord->modifiers}) : Json(std::format("{},{}", chord->key, chord->modifiers)));
            } else if (type == "positioner" && row.value.is_object()) {
                w::Heading(row.text.c_str());
                auto result = edits_.contains(static_cast<int>(index)) ? edits_[static_cast<int>(index)] : row.value;
                for (const auto& [name, saved] : result.items()) {
                    float value = static_cast<float>(Number(saved));
                    if (ImGui::InputFloat(name.c_str(), &value)) { result[name] = value; edits_[static_cast<int>(index)] = result; }
                    if (ImGui::IsItemDeactivatedAfterEdit()) { submit(index, result); edits_.erase(static_cast<int>(index)); }
                }
            } else {
                ImGui::TextWrapped("%s", row.text.c_str());
                if (row.error.empty()) ImGui::TextUnformatted(localization::Format("Unsupported MCM control: {}", type).c_str());
            }
            if (named) w::EndRow(row.help);
            ImGui::EndDisabled();
            if (!named && !row.help.empty()) w::Tooltip(row.help.c_str());
            if (!row.error.empty()) ImGui::TextWrapped("%s", localization::Text(row.error).c_str());
            if (!row.status.empty()) ImGui::TextWrapped("%s", localization::Text(row.status).c_str());
            if (type != "spacer") ImGui::Dummy({0, theme::Px(12)});
            ImGui::PopID();
        }
        ImGui::EndChild();
    }
}
