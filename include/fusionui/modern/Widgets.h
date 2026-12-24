#pragma once

#include "fusionui/FusionUI.h"
#include "fusionui/Windows.h"
#include "fusionui/modern/Peek.h"
#include "fusionui/modern/Theme.h"

#include <imgui.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace fusionui::modern {
    struct TableState {
        std::string sortKey = "name";
        bool ascending = true;
        int page = 0;
        std::uint64_t pendingRequest = 0;
        std::string selected;  // formID / row key
    };
}

namespace fusionui::modern::w {
    // JSON readers that never throw: missing keys give the fallback, numbers print without noise.
    const nlohmann::json& Obj(const nlohmann::json& value, std::string_view key);
    const nlohmann::json& Arr(const nlohmann::json& value, std::string_view key);
    std::string Str(const nlohmann::json& value, std::string_view key, std::string_view fallback = "");
    std::string Text(const nlohmann::json& value);  // any JSON scalar as display text
    double Num(const nlohmann::json& value, std::string_view key, double fallback = 0.0);
    bool Bool(const nlohmann::json& value, std::string_view key, bool fallback = false);
    std::string First(std::initializer_list<std::string> values, std::string_view fallback = "");
    std::string Number(double value, int decimals = 3);
    std::string Hex(std::string_view formID);  // "0x" + formID, "—" when empty
    bool Matches(const nlohmann::json& value, std::string_view query);  // case-insensitive, whole JSON dump

    struct FontScope {
        FontScope(ImFont* font, float cssSize);
        ~FontScope();
        FontScope(const FontScope&) = delete;
        FontScope& operator=(const FontScope&) = delete;
    };

    enum class Tone { Neutral, Accent, Ok, Warn, Error };
    ImU32 ToneColor(Tone tone);

    // The spacing of a settings page, in the current style. The widgets below keep it by themselves; a page that places
    // something by hand takes it from here.
    struct PageGaps {
        float row;      // between rows, and between a heading's line and what is under it
        float section;  // above a heading, and between a page's title and its first row
        float tile;     // between tiles, across and down
        float button;   // between buttons on one line
        float indent;   // from the page's left edge to a row's name
    };
    PageGaps Gaps();
    // Widens the gap after the last item to PageGaps::section. A Heading on a settings page does it by itself.
    void SectionBreak();
    // Right after the BeginChild a page scrolls in: keeps a row's gap between the page and its scrollbar, while it has one.
    // BeginSettingsPage does it by itself.
    void ScrollbarGap();

    void Title(std::string_view text);
    void Heading(std::string_view text, int count = -1);
    // A Heading that is also a button (mouse and pad), with a chevron showing `collapsed`. True when pressed.
    bool HeadingToggle(const char* id, std::string_view text, bool collapsed);
    void Muted(std::string_view text);
    void Wrapped(std::string_view text, ImU32 color = theme::Text);
    void Mono(std::string_view text, ImU32 color = theme::Text);
    void Badge(std::string_view text, Tone tone = Tone::Neutral);
    void Callout(std::string_view text, Tone tone = Tone::Warn);
    void EmptyState(std::string_view text);

    bool Button(const char* label, bool enabled = true, ImVec2 size = {0, 0});
    bool Primary(const char* label, bool enabled = true, ImVec2 size = {0, 0});
    bool Danger(const char* label, bool enabled = true, ImVec2 size = {0, 0});
    // A confirm popup opened with ImGui::OpenPopup(id): the title as a heading over the wrapped text, in the skin while one
    // is begun. The caller draws the buttons and calls ImGui::EndPopup(); false while closed.
    bool BeginConfirm(const char* id, std::string_view title, std::string_view text);
    // Borderless square icon button; `active` tints it with the accent.
    bool Icon(const char* id, const char* glyph, const char* tooltip = nullptr, bool active = false, bool enabled = true);
    // The left bar's width in the Modern theme, before theme::Px.
    inline constexpr float kNavigationWidth = 300;
    // A label too long for the bar ends in "..."; its tooltip has all of it.
    bool NavigationItem(const char* id, const char* label, const char* glyph, bool selected, bool* expanded = nullptr);
    // A NavigationItem with pages of its own, and an arrow for `open`. The caller draws the pages below it, between
    // BeginNavigationPages and EndNavigationPages, while it is open.
    bool NavigationGroup(const char* id, const char* label, const char* glyph, bool selected, bool open);
    void BeginNavigationPages();
    void EndNavigationPages();
    bool Switch(const char* label, bool on, bool enabled = true);
    // A row of joined toggle buttons; returns the index clicked or -1. On a Fusion Settings page, more than three choices
    // or a row too wide for the page is a dropdown instead.
    int Segmented(const char* id, std::span<const char* const> labels, int current);
    // A hotkey button: press it, then a key. Esc or pad B cancels, Backspace or Delete unbinds (0). `vk` is a
    // Windows virtual-key code; true on the frame it changed. `width` 0 sizes it to the key name.
    bool Hotkey(const char* id, int& vk, float width = 0.0F);
    bool Search(const char* id, char* buffer, std::size_t size, const char* hint, float width);
    // Full-width sliders that always show the range they clamp to: the minimum and maximum sit
    // muted inside the frame's edges, the current value in its centre (all three in `format`).
    // Where the frame is too narrow for the ends they move into its tooltip. `id` is drawn by the
    // caller, so it is a hidden ImGui id ("##opacity").
    bool SliderFloat(const char* id, float& value, float min, float max, const char* format = "%.3g",
                     ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp);
    bool SliderInt(const char* id, int& value, int min, int max, const char* format = "%d",
                   ImGuiSliderFlags flags = ImGuiSliderFlags_AlwaysClamp);
    // The same range ends for a slider drawn by other code: the frame is [frameMin, frameMax], the
    // texts are already formatted. Call right after that slider, so the tooltip fallback hovers it.
    void SliderLimits(ImVec2 frameMin, ImVec2 frameMax, const char* minText, const char* maxText, const char* valueText);
    // "‹ 3 / 12 ›"; returns -1, 0 or +1.
    int Pager(const char* id, int page, int pageCount);
    // On a settings control of a Fusion Settings page (Switch, Segmented, sliders), the page's description strip instead.
    void Tooltip(const char* text);
    // One setting: its name on the left and, up to EndRow, its control on the right. `changed` marks a value that is not the
    // default. EndRow's `help` shows in the Fusion Settings description strip (elsewhere a tooltip) while the row is
    // pointed at or holds the controller's focus.
    void BeginRow(std::string_view label, bool changed = false);
    void EndRow(std::string_view help = {});
    // The description of the row that just ended, for code that only knows it after EndRow.
    void RowHelp(std::string_view help);
    // Right after BeginRow: while `live`, a button at the row's right end that puts the setting back. Keeps the room for it
    // either way, so the control does not move. True when pressed.
    bool RowReset(bool live, const char* tooltip = nullptr);
    // One entry of a settings menu's overview: icon, name, what is on its page and a short status ("4 of 9 on") at the right.
    // A summary too long for `width` ends at a comma. True when pressed.
    bool Tile(const char* id, const char* glyph, std::string_view title, std::string_view summary, std::string_view status, float width);
    // A setting group that has a page of its own: its name opens it, `on` (null: none) draws its switch, `status` draws
    // badges before the switch, and `switchHelp` is the switch's tooltip.
    struct LinkRowEvents {
        bool opened = false;
        bool switched = false;
    };
    LinkRowEvents LinkRow(const char* id, std::string_view title, std::string_view summary, const bool* on = nullptr,
                          bool enabled = true, const std::function<void()>& status = {}, std::string_view switchHelp = {});
    // A settings page in a window of the mod's own (not a Fusion Settings panel, which the host already wraps): a scrolling
    // child down to a description strip at the window's bottom. Rows, Segmented and Tooltip inside act as on Fusion Settings.
    void BeginSettingsPage(const char* id);
    void EndSettingsPage();
    // A swatch that opens the shared color picker, preset swatches, the HUD colour and Match HUD / Reset buttons; `rgb` is 0..1.
    // True when it changed this frame. A picker drag changes it every frame: save once the mouse is up.
    bool ColorChooser(const char* id, std::array<float, 3>& rgb, const std::array<float, 3>& fallback, bool offerHud = true);
    // Background opacity and text size sliders for the shared theme::Appearance; every modern app follows
    // the saved result. Returns true while a value changed this frame.
    bool AppearanceSettings(bool familyControlled = false);
    // Crosshair catalog, preview and custom-folder controls; caller owns/persists the selected key.
    bool CrosshairPicker(std::string& choice);
    // The dimmed backdrop and a centred app window (the whole screen when `fullscreen`), with zero padding and
    // item spacing for the app's own layout. maxSize 0 = no cap. Pair with ImGui::End(); `size` gets the window size.
    bool BeginAppWindow(const char* id, ImVec2 display, bool fullscreen, ImVec2 maxSize, ImVec2& size);
    // Expand / compress icon, plus Ctrl+Enter. Flips `fullscreen` and returns true when toggled.
    bool FullscreenToggle(bool& fullscreen);

    // Like BeginAppWindow, but the player can move and resize it. Its rectangle is kept per
    // `saveName` in FusionUI.toml and restored (clamped to `minSize` and the display) next time.
    // Always pair with ImGui::End().
    bool BeginResizableAppWindow(const char* id, std::string_view saveName, ImVec2 display, ImVec2 minSize,
                                 ImVec2 defaultSize, ImVec2& size);

    // The cog and its popover: the client's own rows (if any), then Appearance. Set
    // `toggleRequested` from a hotkey to open or close it. `width` is in unscaled pixels.
    struct QuickSettingsState {
        bool open = false;
        bool toggleRequested = false;
        bool openAtClick = false;
        bool familyControlled = false;
    };
    bool QuickSettings(const char* id, QuickSettingsState& state, const std::function<void()>& rows = {},
                       const char* tooltip = "Quick settings", float width = 340.0F);

    // The eye: click to toggle the peek, press and hold to peek while held. Returns true while peeking.
    bool PeekButton(const char* id, Peek& peek);
    // Scales the alpha of everything the named window and its child windows drew this frame, and of the
    // background scrim. Call after ImGui::End() of that window, with Peek::Opacity().
    void FadeWindow(const char* windowName, float opacity);

    // The burger and the page list of a sidebar. `windowWidth` is the app window's width: below
    // layout::kCompactSidebarBelow the sidebar shows icons whatever the burger says, without
    // changing the saved choice.
    struct NavItem {
        const char* id;
        const char* label;
        const char* icon;
        const char* group = nullptr;
        std::string count{};
    };
    bool SidebarCompact(std::string_view saveName, float windowWidth);
    float SidebarWidth(bool compact);
    // Returns the clicked item's index, or -1.
    int Sidebar(std::string_view saveName, std::span<const NavItem> items, int active, float windowWidth);
    // Top-bar icon listing the other installed B21 windows (fusionui/Windows.h); picking one closes `self` and
    // opens it. Draws nothing when no other window is installed; returns true after a switch.
    bool WindowLauncher(Client& self, std::string_view selfId);

    // The one title bar every Fusion window draws at the top of its app window: icon, title and version on
    // the left, the search box centred, then the right cluster in a fixed order: the window's own `actions`,
    // quick settings, the window launcher, full screen and close. Leave a field empty to drop that control.
    inline constexpr float kTopBarHeight = 58.0F;
    struct TopBar {
        const char* glyph = nullptr;
        const char* title = "";
        std::string_view version{};
        std::function<void()> leading{};      // drawn before the icon (a sidebar burger)
        char* search = nullptr;
        std::size_t searchSize = 0;
        const char* searchHint = "Search";
        bool focusSearch = false;
        std::function<void()> afterSearch{};  // drawn right of the search box
        float afterSearchWidth = 0.0F;        // its scaled width
        std::function<void()> actions{};
        float actionsWidth = 0.0F;            // their scaled width, gaps included
        QuickSettingsState* quick = nullptr;
        std::function<void()> quickRows{};
        const char* quickTooltip = "Quick settings";
        float quickWidth = 340.0F;
        Client* launcherSelf = nullptr;
        std::string_view launcherId{};
        bool* fullscreen = nullptr;
        const char* closeTooltip = nullptr;
    };
    struct TopBarEvents {
        bool searchChanged = false;
        bool fullscreenToggled = false;
        bool close = false;
        bool switchedWindow = false;
        ImGuiID searchId = 0;
    };
    // Draws a child of kTopBarHeight and the hairline under it; the cursor ends below the line.
    TopBarEvents DrawTopBar(const TopBar& bar);

    // A mod's own settings window, drawn as Fusion Settings is: the title bar, a left bar (`navigation`, drawn with
    // NavigationItem and NavigationGroup) and `page` over the description strip, in the player's theme. Movable and resizable
    // like BeginResizableAppWindow. Call after theme::Apply.
    struct SettingsWindow {
        const char* id = "";
        std::string_view saveName{};
        ImVec2 display{};
        ImVec2 minSize{};
        ImVec2 defaultSize{};
        TopBar bar{};
        std::function<void()> navigation{};
        std::function<void()> page{};
        const char* closeKey = nullptr;  // named in the hint under the window, in the themes that draw one
    };
    TopBarEvents DrawSettingsWindow(const SettingsWindow& window);

    // Two-column label/value grid.
    bool BeginProperties(const char* id);
    void Property(std::string_view label, std::string_view value, bool mono = false, ImU32 color = theme::Text);
    void EndProperties();

    // Sortable catalog table over an array of JSON rows.
    struct Column {
        const char* label;
        const char* key;       // row field shown and sorted by
        float width = 0.0F;    // 0 = stretch
        bool mono = false;
        bool sortable = true;
        std::function<std::string(const nlohmann::json&)> text{};  // overrides row[key]
    };
    struct TableEvents {
        int clicked = -1;
        int activated = -1;  // double-click
        bool sortChanged = false;
    };
    // `rowKey` names the field identifying a row for TableState::selected. `trailing` (optional)
    // draws extra per-row controls in a last fixed-width column.
    TableEvents Table(const char* id, std::span<const Column> columns, const nlohmann::json& rows, TableState& table,
                      const char* rowKey = "formID", float trailingWidth = 0.0F,
                      const std::function<void(const nlohmann::json&, int)>& trailing = {}, float height = 0.0F);
}
