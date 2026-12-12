#include "client/SettingsHelp.h"

#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "kit/Localization.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <utility>

namespace fusionui::client::settingshelp {
    namespace {
        ImGuiContext* context{};
        ImGuiWindow* body{};
        ImGuiID control{};
        Page page;

        bool indexing{};
        std::vector<Found> found;
        std::string heading;
        std::string above;  // the text drawn since the last control: the next one's name, else the last one's help

        std::string target;
        int targetPages{};         // page frames left to find it in
        double targetUntil{};      // when its frame goes, once found

        void GiveAboveAsHelp() {
            if (indexing && !above.empty()) NoteHelp(above);
            above.clear();
        }
    }

    void Begin() {
        context = ImGui::GetCurrentContext();
        body = ImGui::GetCurrentWindow();
        control = 0;
        page = {};
        above.clear();
        heading.clear();
        if (!target.empty() && --targetPages < 0) target.clear();
    }

    Page End() {
        context = nullptr;
        body = nullptr;
        return std::exchange(page, {});
    }

    float StripHeight() { return modern::theme::Px(76); }

    void DrawStrip(const Page& help, ImVec2 min, ImVec2 max) {
        namespace theme = modern::theme;
        namespace sk = modern::w::skin;
        const bool skinned = sk::Active();
        const ImU32 accent = skinned ? sk::P().accent : theme::Accent, dim = skinned ? sk::P().dim : theme::Muted;
        auto* list = ImGui::GetWindowDrawList();
        auto* font = ImGui::GetFont();
        list->AddRectFilled(min, max, IM_COL32(0, 0, 0, 130));
        list->AddRectFilled(min, {min.x + theme::Px(3), max.y}, accent);
        const float pad = theme::Px(18), room = max.y - min.y - theme::Px(12), width = max.x - min.x - pad * 2;
        float size = ImGui::GetFontSize();
        const auto centred = [&](float x, const std::string& text, ImU32 ink) {
            list->AddText(font, size, {x, (min.y + max.y - size) / 2}, ink, text.c_str());
        };
        if (help.text.empty()) {
            centred(min.x + pad, localization::Text("Point at a setting, or select it with the controller, to read what it does."), dim);
            if (!help.changed) return;
            const auto legend = localization::Text("changed from default");
            const float x = max.x - pad - font->CalcTextSizeA(size, FLT_MAX, 0, legend.c_str()).x;
            list->AddCircleFilled({x - theme::Px(12), (min.y + max.y) / 2}, theme::Px(4), accent);
            centred(x, legend, dim);
            return;
        }
        const auto height = [&] { return font->CalcTextSizeA(size, FLT_MAX, width, help.text.c_str()).y; };
        while (height() > room && size > ImGui::GetFontSize() * 0.7F) size *= 0.95F;
        list->PushClipRect(min, max, true);
        list->AddText(font, size, {min.x + pad, (min.y + max.y - std::min(height(), room)) / 2},
                      skinned ? sk::P().text : theme::Text, help.text.c_str(), nullptr, width);
        list->PopClipRect();
    }

    bool InPage() {
        if (!body || ImGui::GetCurrentContext() != context) return false;
        for (const auto* window = ImGui::GetCurrentWindow(); window; window = window->ParentWindow)
            if (window == body) return true;
        return false;
    }

    void Offer(std::string_view text, bool pointedAt) {
        page.used = true;
        if (pointedAt) page.text = text;
    }

    void NoteChanged() { page.changed = true; }

    void MarkControl(std::string_view label) {
        if (!indexing && !InPage()) return;
        control = ImGui::GetItemID();
        std::string name(label.substr(0, label.find("##")));
        if (name.empty()) name = std::exchange(above, {});
        else GiveAboveAsHelp();
        if (name.empty()) name = heading;
        if (!indexing) CheckTarget(name);
        else if (!name.empty() && (found.empty() || found.back().label != name)) found.push_back({name, heading == name ? std::string{} : heading, {}});
    }

    void BeginIndex() {
        indexing = true;
        found.clear();
        heading.clear();
        above.clear();
    }

    std::vector<Found> EndIndex() {
        GiveAboveAsHelp();
        indexing = false;
        return std::exchange(found, {});
    }

    void NoteHeading(std::string_view text) {
        if (!indexing && !InPage()) return;
        GiveAboveAsHelp();
        heading = text;
        if (indexing) found.push_back({heading, {}, {}});
        else CheckTarget(text);
    }

    void NoteText(std::string_view text) {
        if (!indexing && !InPage()) return;
        GiveAboveAsHelp();
        above = text;
    }

    bool NoteHelp(std::string_view help) {
        if (!indexing) return false;
        if (!found.empty()) found.back().help += (found.back().help.empty() ? "" : " ") + std::string(help);
        return true;
    }

    void SetTarget(std::string_view label) {
        target = label;
        targetPages = 30;
        targetUntil = 0;
    }

    void CheckTarget(std::string_view label) {
        if (target.empty() || label != target || !InPage()) return;
        if (targetUntil == 0) {
            ImGui::SetScrollHereY(0.3F);
            targetUntil = ImGui::GetTime() + 2.5;
        }
        targetPages = 30;
        if (ImGui::GetTime() > targetUntil) {
            target.clear();
            return;
        }
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const float pad = modern::theme::Px(2);
        const ImU32 ink = modern::w::skin::Active() ? modern::w::skin::P().accent : modern::theme::Accent;
        auto* list = ImGui::GetWindowDrawList();
        // Past the page's edge: a control can start right on it.
        list->PushClipRect({min.x - pad * 2, ImGui::GetWindowPos().y}, {max.x + pad * 2, ImGui::GetWindowPos().y + ImGui::GetWindowHeight()});
        list->AddRect({min.x - pad, min.y - pad}, {max.x + pad, max.y + pad}, ink, 0, 0, modern::theme::Px(2));
        list->PopClipRect();
    }

    bool IsControl() { return control && control == ImGui::GetItemID() && InPage(); }
}
