#pragma once
#include <imgui.h>

#include <string>
#include <string_view>
#include <vector>

// Fusion Settings' description strip: what the setting under the pointer or the controller's focus does.
namespace fusionui::client::settingshelp {
    // Around one panel's page, every frame; the current window is the page body.
    void Begin();
    struct Page {
        bool used{};        // a row with a description was drawn
        bool changed{};     // a row marked as changed from its default was drawn
        std::string text;   // empty: nothing is pointed at
    };
    Page End();
    float StripHeight();
    void DrawStrip(const Page& page, ImVec2 min, ImVec2 max);

    // True while the current window draws inside the page body.
    bool InPage();
    void Offer(std::string_view text, bool pointedAt);
    void NoteChanged();
    // The last ImGui item is a settings control: a Tooltip on it goes to the strip. `label` is the name the control
    // shows itself ("##id": none, so the text above it names it).
    void MarkControl(std::string_view label = {});
    bool IsControl();

    // What a page shows, for the search: between BeginIndex and EndIndex the widgets report instead of helping the player.
    struct Found {
        std::string label, section, help;
    };
    void BeginIndex();
    std::vector<Found> EndIndex();
    void NoteHeading(std::string_view text);
    void NoteText(std::string_view text);
    // True while indexing: `help` belongs to the last control.
    bool NoteHelp(std::string_view help);

    // The next page with a setting of this name scrolls to it and frames it for a moment.
    void SetTarget(std::string_view label);
    // The last ImGui item is the setting called `label`.
    void CheckTarget(std::string_view label);
}
