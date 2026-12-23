#include "client/KeybindingsView.h"
#include "kit/Localization.h"
#include "fusionui/modern/Widgets.h"
#include <algorithm>
#include <cctype>
#include <format>
#include <set>

namespace fusionui::keys {
    namespace {
        namespace t = modern::theme;
        namespace w = modern::w;
        std::string Lower(std::string text) {
            std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return text;
        }
        std::string Scope(const Binding& b) {
            std::string result;
            for (const auto& c : b.contexts) { if (!result.empty()) result += ", "; result += c == "*" ? localization::Text("All states") : localization::Text(c); }
            return result.empty() ? localization::Text("State unknown") : result;
        }
        bool MatchesSearch(const Binding& b, std::string_view query) {
            if (query.empty()) return true;
            const auto chord = ChordName(b);
            const auto scope = Scope(b);
            auto raw = b.label + " " + b.source + " " + chord + " " + b.trigger + " " + scope;
            for (const auto& context : b.contexts) raw += " " + context;
            if (Lower(std::move(raw)).find(query) != std::string::npos) return true;
            return Lower(localization::Text(b.label) + " " + localization::Text(b.source) + " " + chord + " " +
                         localization::Text(b.trigger) + " " + scope).find(query) != std::string::npos;
        }
    }
    void View::Navigation() {
        if (w::NavigationItem("##bindings", localization::Text("Bindings").c_str(), modern::icon::Keyboard, !coverage_)) coverage_ = false;
        if (w::NavigationItem("##coverage", localization::Text("Discovery coverage").c_str(), modern::icon::Info, coverage_)) coverage_ = true;
    }
    void View::Key(const Snapshot& snapshot, const std::vector<std::size_t>& visible, int code,
                   float x, float y, float width, float height) {
        std::vector<std::size_t> rows;
        auto level = Collision::None;
        for (const auto row : visible) if (snapshot.bindings[row].key == code) {
            rows.push_back(row); level = std::max(level, levels_[row]);
        }
        const auto border = level == Collision::Overlap ? t::Error : level == Collision::Possible ? t::Warn :
            rows.empty() ? t::Border : t::Accent;
        const auto fill = level == Collision::Overlap ? t::ErrorFill : level == Collision::Possible ? t::WarnFill :
            rows.empty() ? t::Background : t::AccentSoft;
        ImGui::SetCursorPos({x, y});
        ImGui::PushID(code);
        const bool clicked = ImGui::Button("##key", {width, height});
        if (clicked) selectedKey_ = selectedKey_ == code ? -1 : code;
        const auto a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
        auto* draw = ImGui::GetWindowDrawList();
        draw->AddRectFilled(a, b, fill, t::Px(3));
        draw->AddRect(a, b, selectedKey_ == code || ImGui::IsItemHovered() || ImGui::IsItemFocused() ? t::Text : border,
            t::Px(3), 0, selectedKey_ == code ? 2.0F : 1.0F);
        const auto label = KeyName(code);
        const float fontSize = std::min(t::Px(14), height * 0.36F);
        ImGui::PushFont(t::CurrentFonts().body, fontSize);
        const auto textSize = ImGui::CalcTextSize(label.c_str());
        draw->PushClipRect(a, b, true);
        draw->AddText({a.x + std::max(3.0F, (width - textSize.x) / 2), a.y + (height - textSize.y) / 2},
            rows.empty() ? t::Faint : t::Text, label.c_str());
        if (rows.size() > 1) draw->AddCircleFilled({b.x - 5, a.y + 5}, 2.5F, border);
        draw->PopClipRect();
        ImGui::PopFont();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::BeginTooltip();
            ImGui::TextUnformatted(label.c_str());
            if (rows.empty()) ImGui::TextDisabled("%s", localization::Text("No discovered binding in this filter").c_str());
            for (const auto row : rows) {
                const auto& item = snapshot.bindings[row];
                ImGui::Text("%s  |  %s", localization::Text(item.label).c_str(), localization::Text(item.source).c_str());
                ImGui::TextDisabled("%s  /  %s  /  %s", ChordName(item).c_str(), localization::Text(item.trigger).c_str(), Scope(item).c_str());
            }
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    void View::Map(const Snapshot& snapshot, const std::vector<std::size_t>& visible) {
        const float width = ImGui::GetContentRegionAvail().x;
        const float unit = std::min(t::Px(44), (width - 12) / 28.0F);
        const float height = gamepad_ ? std::clamp(ImGui::GetContentRegionAvail().y-t::Px(42),t::Px(270),t::Px(430)) : unit * 6.6F;
        diagramClicked_=false;
        ImGui::PushStyleColor(ImGuiCol_ChildBg, t::Surface);
        ImGui::BeginChild("inputMap", {0, height + t::Px(20)}, ImGuiChildFlags_Borders, ImGuiWindowFlags_NoScrollbar);
        ImGui::PopStyleColor();
        const float ox = std::max(6.0F, (width - unit * 27.6F) / 2), oy = t::Px(10);
        const auto key = [&](int code, float x, float y, float w = 1.0F) {
            Key(snapshot, visible, code, ox + x * unit, oy + y * unit, w * unit - 3, unit - 3);
        };
        if (!gamepad_) {
            key(1, 0, 0);
            for (int i = 0; i < 12; ++i) key(i < 10 ? 59 + i : 87 + i - 10, 2.0F + i + (i / 4) * 0.3F, 0);
            key(183, 15.5F, 0); key(70, 16.5F, 0); key(197, 17.5F, 0);
            struct KeyWidth { int code; float width; };
            const auto row = [&](std::initializer_list<KeyWidth> codes, float y) {
                float x = 0;
                for (const auto& [code, w] : codes) { key(code, x, y, w); x += w; }
            };
            row({{41,1},{2,1},{3,1},{4,1},{5,1},{6,1},{7,1},{8,1},{9,1},{10,1},{11,1},{12,1},{13,1},{14,2}}, 1.3F);
            row({{15,1.5F},{16,1},{17,1},{18,1},{19,1},{20,1},{21,1},{22,1},{23,1},{24,1},{25,1},{26,1},{27,1},{43,1.5F}}, 2.3F);
            row({{58,1.75F},{30,1},{31,1},{32,1},{33,1},{34,1},{35,1},{36,1},{37,1},{38,1},{39,1},{40,1},{28,2.25F}}, 3.3F);
            row({{42,2.25F},{44,1},{45,1},{46,1},{47,1},{48,1},{49,1},{50,1},{51,1},{52,1},{53,1},{54,2.75F}}, 4.3F);
            row({{29,1.25F},{219,1.25F},{56,1.25F},{57,6.25F},{184,1.25F},{220,1.25F},{221,1.25F},{157,1.25F}}, 5.3F);
            const int nav[]{210,199,201,211,207,209};
            for (int i = 0; i < 6; ++i) key(nav[i], 15.5F + i % 3, 1.3F + i / 3);
            key(200,16.5F,4.3F); key(203,15.5F,5.3F); key(208,16.5F,5.3F); key(205,17.5F,5.3F);
            key(69,19,1.3F); key(181,20,1.3F); key(55,21,1.3F); key(74,22,1.3F);
            const int num[]{71,72,73,75,76,77,79,80,81};
            for (int i = 0; i < 9; ++i) key(num[i],19.0F + i % 3,2.3F + i / 3);
            key(82,19,5.3F,2); key(83,21,5.3F);
            Key(snapshot,visible,78,ox+22*unit,oy+2.3F*unit,unit-3,unit*2-3);
            Key(snapshot,visible,156,ox+22*unit,oy+4.3F*unit,unit-3,unit*2-3);
            Mouse(snapshot,visible,{ox+23.5F*unit,oy+0.2F*unit},unit*0.027F);
            key(261,23.5F,5.3F,1.3F); key(262,24.8F,5.3F,1.3F); key(263,26.1F,5.3F,1.3F);
        } else {
            Controller(snapshot,visible,width,height);
        }
        ImGui::EndChild();
        if (gamepad_ && diagramClicked_) ImGui::OpenPopup("padDetails");
        if (ImGui::BeginPopup("padDetails")) {
            ImGui::TextUnformatted(KeyName(selectedKey_).c_str());
            bool found{};
            for (const auto i : visible) {
                const auto& binding=snapshot.bindings[i]; if (binding.key!=selectedKey_) continue;
                found=true; ImGui::Separator();
                ImGui::Text("%s / %s",localization::Text(binding.label).c_str(),localization::Text(binding.source).c_str());
                ImGui::TextDisabled("%s / %s",Scope(binding).c_str(),localization::Text(binding.trigger).c_str());
                if (!binding.conditions.empty()) {
                    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+t::Px(430));
                    ImGui::TextUnformatted(binding.conditions.c_str()); ImGui::PopTextWrapPos();
                }
                for (const auto& conflict : snapshot.conflicts) if (conflict.first==i || conflict.second==i) {
                    const auto& peer=snapshot.bindings[conflict.first==i ? conflict.second : conflict.first];
                    if (InContext(peer,context_)) ImGui::TextColored(t::Vec(conflict.kind==Collision::Overlap ? t::Error : t::Warn),
                        "%s: %s / %s (%s)",(conflict.kind==Collision::Overlap ? localization::Text("Overlap") : localization::Text("Possible")).c_str(),
                        localization::Text(peer.label).c_str(),localization::Text(peer.source).c_str(),localization::Text(peer.trigger).c_str());
                }
            }
            if (!found) ImGui::TextDisabled("%s", localization::Text("No discovered binding in this filter").c_str());
            ImGui::EndPopup();
        }
    }
    void View::Coverage(const Snapshot& snapshot) {
        w::Title(localization::Text("Discovery coverage"));
        ImGui::TextWrapped("%s", localization::Text("Fallout 4 control tables, MCM keybind definitions and native providers are discoverable. F4SE has no public registry of private native hotkeys. Plugins below may have additional bindings.").c_str());
        ImGui::Spacing();
        for (const auto& source : snapshot.sources) {
            ImGui::TextUnformatted(localization::Format("{}  ({} bindings)", localization::Text(source.label), source.count).c_str());
            ImGui::TextDisabled("%s", localization::Text(source.status).c_str());
        }
        ImGui::Spacing(); w::Heading(localization::Text("Native plugins without published bindings"));
        if (snapshot.undisclosed.empty()) ImGui::TextDisabled("%s", localization::Text("None found. Papyrus/private handlers can still be undisclosed.").c_str());
        for (const auto& module : snapshot.undisclosed) ImGui::BulletText("%s", module.c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("%s", localization::Text("State filters describe declared input contexts, not a simulation of every menu priority or mod condition. Pip-Boy includes shared menu navigation. Activation distinguishes press, tap, hold and release where known. Unknown handlers are not assumed to use press. Overlap means the declared key, modifiers, state and activation coincide; possible collisions need their conditions checked.").c_str());
    }
    bool View::Draw(const Editing& editing) {
        const auto& snapshot = *editing.snapshot;
        ImGui::SetCursorPos({t::Px(24),t::Px(20)});
        ImGui::BeginChild("keybindingsContent", { -t::Px(24), -t::Px(16) });
        if (coverage_) { Coverage(snapshot); ImGui::EndChild(); return false; }
        w::Title(localization::Text("Keybindings"));
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth() - t::Px(115));
        const bool refresh = ImGui::Button(localization::Text("Refresh").c_str(), {t::Px(100),0});
        if (ImGui::RadioButton(localization::Text("Keyboard / mouse").c_str(), !gamepad_)) { gamepad_=false; selectedKey_=-1; }
        ImGui::SameLine();
        if (ImGui::RadioButton(localization::Text("Controller").c_str(), gamepad_)) { gamepad_=true; showMap_=true; selectedKey_=-1; }
        ImGui::SameLine();
        ImGui::SetCursorPosX(ImGui::GetWindowWidth()-t::Px(145));
        ImGui::Checkbox(localization::Text("Show input map").c_str(),&showMap_);
        std::vector<std::string> contexts{"Gameplay", "Pip-Boy"}, sources;
        for (const auto& b : snapshot.bindings) {
            for (const auto& c : b.contexts) if (c != "*" && std::ranges::find(contexts,c)==contexts.end()) contexts.push_back(c);
            if (std::ranges::find(sources,b.source)==sources.end()) sources.push_back(b.source);
        }
        std::ranges::sort(contexts); std::ranges::sort(sources);
        const auto combo = [](const char* id, std::string& selected, const std::vector<std::string>& choices, const char* all, float width) {
            ImGui::SetNextItemWidth(width);
            const auto preview = selected.empty() ? std::string(all) : localization::Text(selected);
            if (ImGui::BeginCombo(id, preview.c_str())) {
                if (ImGui::Selectable(all, selected.empty())) selected.clear();
                for (const auto& choice : choices) {
                    ImGui::PushID(choice.c_str());
                    if (ImGui::Selectable(localization::Text(choice).c_str(), selected == choice)) selected = choice;
                    ImGui::PopID();
                }
                ImGui::EndCombo();
            }
        };
        const float fieldWidth = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x * 2) / 3;
        combo("##state",context_,contexts,localization::Text("All states").c_str(),fieldWidth); ImGui::SameLine();
        combo("##source",source_,sources,localization::Text("All sources").c_str(),fieldWidth); ImGui::SameLine();
        ImGui::SetNextItemWidth(fieldWidth); ImGui::InputTextWithHint("##search",localization::Text("Search actions or keys").c_str(),search_.data(),search_.size());
        ImGui::Checkbox(localization::Text("Conflicts only").c_str(), &conflictsOnly_); ImGui::SameLine();
        ImGui::TextColored(t::Vec(t::Error), "%s", localization::Text("Overlap").c_str()); ImGui::SameLine();
        ImGui::TextColored(t::Vec(t::Warn), "%s", localization::Text("Possible").c_str()); ImGui::SameLine();
        ImGui::TextDisabled("%s", localization::Text("Click a key to filter").c_str());
        std::vector<std::size_t> visible;
        levels_.assign(snapshot.bindings.size(),Collision::None);
        for (const auto& conflict : snapshot.conflicts) {
            if (!InContext(snapshot.bindings[conflict.first],context_) || !InContext(snapshot.bindings[conflict.second],context_)) continue;
            levels_[conflict.first]=std::max(levels_[conflict.first],conflict.kind);
            levels_[conflict.second]=std::max(levels_[conflict.second],conflict.kind);
        }
        const auto query = Lower(search_.data());
        for (std::size_t i=0; i<snapshot.bindings.size(); ++i) {
            const auto& b=snapshot.bindings[i];
            if ((b.key && (b.key>=266)!=gamepad_) || !InContext(b,context_) || (!source_.empty() && source_!=b.source)) continue;
            if (conflictsOnly_ && levels_[i]==Collision::None) continue;
            if (!MatchesSearch(b, query)) continue;
            visible.push_back(i);
        }
        std::ranges::stable_sort(visible,[&](auto a,auto b) {
            if (levels_[a]!=levels_[b]) return levels_[a]>levels_[b];
            const auto& first=snapshot.bindings[a]; const auto& second=snapshot.bindings[b];
            if (!first.key != !second.key) return second.key==0;
            if (first.key!=second.key) return first.key<second.key;
            return first.label<second.label;
        });
        if (showMap_) Map(snapshot, visible);
        std::size_t count{};
        std::set<std::string_view> visibleSources;
        for (const auto i : visible) if (selectedKey_<0 || selectedKey_==snapshot.bindings[i].key) {
            ++count; visibleSources.insert(snapshot.bindings[i].source);
        }
        const auto sourceCount = visibleSources.size();
        const auto summary = localization::Format("{} bindings  /  {} sources", count, sourceCount);
        ImGui::TextDisabled("%s", summary.c_str());
        if (selectedKey_>=0) {
            ImGui::SameLine();
            const auto keyName = KeyName(selectedKey_);
            const auto clearFilter = localization::Format("Clear {} filter", keyName);
            if (ImGui::SmallButton(clearFilter.c_str())) selectedKey_=-1;
        }
        if (showMap_ && gamepad_ && ImGui::GetContentRegionAvail().y<t::Px(130)) { ImGui::EndChild(); return refresh; }
        if (ImGui::BeginTable("bindings",5,ImGuiTableFlags_RowBg|ImGuiTableFlags_BordersInnerH|ImGuiTableFlags_ScrollY|ImGuiTableFlags_Resizable, {0, std::max(t::Px(120),ImGui::GetContentRegionAvail().y)})) {
            ImGui::TableSetupColumn(localization::Text("Action").c_str(),ImGuiTableColumnFlags_WidthStretch,2.2F);
            ImGui::TableSetupColumn(localization::Text("Binding").c_str(),ImGuiTableColumnFlags_WidthStretch,2.0F);
            ImGui::TableSetupColumn(localization::Text("Activation").c_str(),ImGuiTableColumnFlags_WidthStretch,1.4F);
            ImGui::TableSetupColumn(localization::Text("Source / State").c_str(),ImGuiTableColumnFlags_WidthStretch,2.4F);
            ImGui::TableSetupColumn(localization::Text("Conflicts").c_str(),ImGuiTableColumnFlags_WidthStretch,1.0F);
            ImGui::TableSetupScrollFreeze(0,1); ImGui::TableHeadersRow();
            for (const auto i : visible) {
                const auto& b=snapshot.bindings[i]; if (selectedKey_>=0 && selectedKey_!=b.key) continue;
                ImGui::PushID(static_cast<int>(i)); ImGui::TableNextRow(); ImGui::TableNextColumn();
                if (ImGui::Selectable(localization::Text(b.label).c_str())) ImGui::OpenPopup("details");
                if (ImGui::BeginPopup("details")) {
                    ImGui::TextUnformatted(localization::Text(b.label).c_str()); ImGui::TextDisabled("%s / %s", localization::Text(b.source).c_str(), Scope(b).c_str());
                    ImGui::Text("%s (%s)",ChordName(b).c_str(),localization::Text(b.trigger).c_str());
                    if (!b.conditions.empty()) { ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+t::Px(480)); ImGui::TextUnformatted(b.conditions.c_str()); ImGui::PopTextWrapPos(); }
                    for (const auto& c : snapshot.conflicts) if (c.first==i || c.second==i) {
                        const auto& peer=snapshot.bindings[c.first==i ? c.second : c.first];
                        if (InContext(peer,context_)) ImGui::BulletText("%s: %s / %s (%s; %s)",(c.kind==Collision::Overlap ? localization::Text("Overlap") : localization::Text("Possible")).c_str(),
                            localization::Text(peer.label).c_str(),localization::Text(peer.source).c_str(),Scope(peer).c_str(),localization::Text(peer.trigger).c_str());
                    }
                    ImGui::EndPopup();
                }
                ImGui::TableNextColumn();
                if (const auto own=snapshot.editable.find(i); own==snapshot.editable.end()) ImGui::TextUnformatted(ChordName(b).c_str());
                else if (const auto chord=chords_.Draw(own->second.chord,b,&editing,own->second.fallback,own->second.handled)) editing.set(own->second,*chord);
                ImGui::TableNextColumn(); ImGui::TextWrapped("%s",localization::Text(b.trigger).c_str());
                ImGui::TableNextColumn(); ImGui::TextUnformatted(localization::Text(b.source).c_str()); ImGui::TextDisabled("%s", Scope(b).c_str());
                ImGui::TableNextColumn(); const auto level=levels_[i];
                ImGui::TextColored(t::Vec(level==Collision::Overlap ? t::Error : level==Collision::Possible ? t::Warn : t::Faint), "%s", (level==Collision::Overlap ? localization::Text("Overlap") : level==Collision::Possible ? localization::Text("Possible") : localization::Text("Clear")).c_str());
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
        ImGui::EndChild(); return refresh;
    }
}
