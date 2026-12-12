#include "client/ChordEditor.h"
#include "fusionui/modern/Widgets.h"
#include "kit/Localization.h"

#include <algorithm>
#include <format>

namespace fusionui::keys {
    std::optional<Chord> ChordEditor::Draw(Chord current, const Binding& self, const Editing* editing, Chord fallback, bool handled) {
        namespace w = modern::w;
        ImGui::PushID("chord");
        std::optional<Chord> result;
        const auto id = ImGui::GetID("##editor");
        auto shown = self;
        shown.key = FromKeyCode(current.key);
        shown.modifiers = current.modifiers;
        const bool capturing = active_ == id && capture_ != client::KeyCapture::Idle;
        const auto label = capturing ? localization::Text("Press a key (Esc cancels, Backspace clears)") :
            current.key ? ChordName(shown) : localization::Text("Unbound");
        if (w::Button(std::format("{}###key", label).c_str())) {
            if (capturing) Cancel();
            else { active_ = id; capture_ = client::KeyCapture::Waiting; }
        }
        if (active_ == id && client::StepChordCapture(capture_, picked_, ImGui::GetItemID())) {
            shown.key = FromKeyCode(picked_.key);
            shown.modifiers = picked_.modifiers;
            against_ = editing ? editing->snapshot : nullptr;
            rivals_ = picked_.key && against_ ? Rivals(*against_, shown) : std::vector<std::size_t>{};
            if (rivals_.empty()) result = picked_;
            else ImGui::OpenPopup("rivals");
        }
        if (current.key && !capturing) {
            ImGui::SameLine();
            if (w::Button(localization::Text("Clear").c_str())) result = Chord{};
        }
        if (fallback.key && fallback != current && !capturing) {
            ImGui::SameLine();
            if (w::Button(localization::Text("Reset").c_str())) result = fallback;
        }
        if (ImGui::BeginPopup("rivals")) {
            ImGui::TextUnformatted(localization::Text("This key is already used by:").c_str());
            bool replaceable{};
            constexpr std::size_t listed = 8;
            for (std::size_t i = 0; i < rivals_.size(); ++i) {
                const auto& rival = against_->bindings[rivals_[i]];
                replaceable = replaceable || against_->editable.contains(rivals_[i]);
                if (i < listed) ImGui::BulletText("%s / %s", localization::Text(rival.label).c_str(), localization::Text(rival.source).c_str());
            }
            if (rivals_.size() > listed) ImGui::TextDisabled("+%d", static_cast<int>(rivals_.size() - listed));
            ImGui::Spacing();
            if (w::Button((handled ? localization::Text("Use it anyway") : localization::Text("Use for both")).c_str())) { result = picked_; ImGui::CloseCurrentPopup(); }
            ImGui::SameLine();
            if (replaceable) {
                if (w::Button(localization::Text("Replace").c_str())) {
                    for (const auto rival : rivals_)
                        if (const auto found = against_->editable.find(rival); found != against_->editable.end()) editing->set(found->second, {});
                    result = picked_;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
            }
            if (w::Button(localization::Text("Cancel").c_str())) ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        ImGui::PopID();
        return result;
    }
}
