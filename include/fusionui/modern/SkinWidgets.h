#pragma once

#include "fusionui/modern/Skin.h"
#include "fusionui/modern/Theme.h"

#include <imgui.h>

#include <string>
#include <string_view>

// The menu skins (Skin.h) drawn with ImGui. A client opts in for one frame: skin::Begin(skin, hud) before its window,
// skin::End() after it. While a skin is begun, w::Button / Primary / Danger / Switch / SliderFloat / SliderInt /
// NavigationItem draw the skin's look; with none begun every widget draws as before, so other clients are untouched.
// Interactive pieces stay stock ImGui items (InvisibleButton with nav, SliderFloat), so mouse, keyboard, gamepad and
// Ctrl+click typing keep working; the skin only paints over their rects.
namespace fusionui::modern::w::skin {
    using namespace fusionui::modern::skin;

    // Text sizes are CSS px of the condensed face; ImGui px = css * kEm.
    inline constexpr float kEm = 2400.0F / 2048.0F;

    // The skin look a theme family draws: its game's look, Modern the theme's colours.
    constexpr Look LookFor(theme::Family family) {
        switch (family) {
        case theme::Family::Fallout4: return Look::Fo4;
        case theme::Family::Fallout76: return Look::Fo76;
        case theme::Family::Skyrim: return Look::Skyrim;
        case theme::Family::Starfield: return Look::Starfield;
        case theme::Family::Fallout3:
        case theme::Family::NewVegas: return Look::Classic;
        default: return Look::Themed;
        }
    }

    // The skin of the active theme family (call after theme::Apply, LookFor): Fallout 4 draws skin 0, Fallout 76 skin 1,
    // Skyrim, Starfield and Fallout 3 / New Vegas their game's look (Skin.h ForLook), Modern skin 1's layout in its own
    // colours (Skin.h FromTheme). `hud` tints every look but Fallout 76 and Modern.
    void Begin(ImU32 hud);
    // One numbered skin (0 FO4 skin, 1 second skin), whatever the theme.
    void Begin(int skin, ImU32 hud);
    void End();
    bool Active();
    // The numbered look closest to the active theme family: 0 for Fallout 4, 1 otherwise (the compile pane's skin).
    int ThemeSkin();
    const Palette& P();
    bool Fo4();
    float S(float v);  // px at 1080 -> screen px

    // The skin's mouse cursors (SkinCursor.h). Begin stamps the frame; DrawCursor draws the arrow or the text I-beam
    // when a skin was begun this frame and returns false otherwise (and for any other shape).
    void MarkCursorFrame(bool fo4);
    int CursorSkin();  // 0 FO4 skin, 1 second skin, -1 no skin this frame
    bool DrawCursor(ImDrawList* list, ImGuiMouseCursor shape, ImVec2 pos, ImU32 hud, float scale);

    // Stock widget colours and shapes for the skin. Push before the window Begin, pop after its End.
    void PushStyle();
    void PopStyle();

    enum class Al { Left, Centre, Right };
    ImFont* Font(bool bold);
    // ImGui px of css text in the look's face: the condensed face's kEm, the other games' faces at their own em
    // (core/StyleFonts.h FontEm).
    float Px(float css, bool bold = false);
    float TextW(float css, std::string_view text, bool bold, float spacing = 0);
    // `text`, or as much of its start as fits in `room` with "..." after it. `width` measures a std::string_view.
    template <class Width>
    std::string Shortened(std::string_view text, float room, const Width& width) {
        std::string shown(text);
        while (!text.empty() && width(shown) > room) {
            // A whole UTF-8 letter at a time.
            while (text.size() > 1 && (static_cast<unsigned char>(text.back()) & 0xC0) == 0x80) text.remove_suffix(1);
            text.remove_suffix(1);
            shown = std::string(text) + "...";
        }
        return shown;
    }
    // CAPS, except in a look set in mixed case (Skin.h Capitals).
    std::string Caps(std::string_view text);
    // Words placed by their capitals' ink centre on cy, with the skin's +2/+1 edge copies.
    void Words(ImDrawList* dl, float x, float cy, float css, std::string_view text, ImU32 ink, bool bold, Al al = Al::Left,
               float spacing = 0, bool edge = true);
    // Top-left text at pos with the skin's +2/+1 shadow passes (used by the perf overlays).
    void DrawShadowedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 ink, std::string_view text);
    // Stock ImGui text item layout with the skin's +2/+1 shadow passes painted at the item rect.
    void ShadowTextItem(std::string_view text, ImU32 ink);

    void Box(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c);
    void Frame1(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c);
    void Brackets(ImDrawList* dl, float x0, float y0, float x1, float y1);
    // A pane: glass, then the look's frame (FO4 brackets, Skyrim's double rules and diamonds, Starfield's rule and edge bar,
    // FO3 / FNV's soft backing in side brackets) or the second skin's one-line frame.
    void Pane(ImDrawList* dl, const Rc& r);
    // A rect in Fusion HUD's panel frame for a look that draws its own (Skin.h FramesItself; styles/Frames.h Panel): Skyrim's
    // double rules and diamonds, Starfield's rule and edge bar, FO3 / FNV's soft backing in side brackets. `line` draws the
    // rules / frame / brackets, `ink` the diamonds and the edge bar; `s` is the px scale. No skin need be begun (tool windows).
    void FramePane(ImDrawList* dl, Look look, const Rc& r, ImU32 glass, ImU32 line, ImU32 ink, float s);
    // Sidebar pane: darker glass step in the second skin, same as Pane in FO4.
    void SidePane(ImDrawList* dl, const Rc& r);
    // Card/row body tint: subtle lift over page glass in the second skin, 0 in FO4.
    ImU32 CardBg();
    // A pane whose glass takes an explicit opacity (used by the perf overlays).
    void PaneWithAlpha(ImDrawList* dl, const Rc& r, float alpha);
    // The selection band: gold, light in the middle (second skin); Skyrim's rules and diamonds, FO3 / FNV's tinted box.
    void Band(ImDrawList* dl, float x0, float y0, float x1, float y1);
    void Head(ImDrawList* dl, float x0, float y0, float x1, float y1);
    void Caret(ImDrawList* dl, float cx, float cy, bool open, ImU32 c, bool edge = true);
    void Triangle(ImDrawList* dl, float cx, float cy, bool right, ImU32 c, bool edge);
    void Magnifier(ImDrawList* dl, float cx, float cy, ImU32 c);
    void CheckMark(ImDrawList* dl, float x, float cy, bool on, bool grey, bool head);
    void ButtonMark(ImDrawList* dl, float x, float cy, float w, std::string_view caps, bool danger, bool hover, bool primary = false,
                    bool enabled = true);
    float ButtonWidth(std::string_view label);
    // Slider paint over a stock slider rect: rail, thumb, number box to the right (outside the item).
    void SliderMark(ImDrawList* dl, const ImVec2& min, const ImVec2& max, float fraction, std::string_view number, bool grey);
    // The width a slider item gets so its rail, gap and number box fit in avail.
    float RailWidth(float avail);
    // The reset mark: 22 x 20 box, U+21BA; live (changed and usable) = red frame + glyph.
    void ResetMark(ImDrawList* dl, float x, float cy, bool live);

    // The skinned bodies of w::Button / Primary / Danger, Switch, SliderFloat / SliderInt and NavigationItem.
    bool ButtonItem(const char* label, bool enabled, ImVec2 size, bool danger, bool primary);
    bool SwitchItem(const char* label, bool on, bool enabled);
    bool SliderFloatItem(const char* id, float& value, float min, float max, const char* format, ImGuiSliderFlags flags);
    bool SliderIntItem(const char* id, int& value, int min, int max, const char* format, ImGuiSliderFlags flags);
    bool NavPage(const char* id, std::string_view label, bool selected);

    // Scroll bar paint (Skin.h Scroll); PopStyle paints it over every window begun since PushStyle.
    void ScrollMark(ImDrawList* dl, const ScrollPlaces& r);
    // Badge: CAPS kBadgeText in a kBadgeH box with a 1 px frame in the tone's ink (tone as Skin.h ToneInk).
    void BadgeItem(std::string_view text, int tone);
    // Callout: field box across the line, kCalloutBar tone bar on the left, wrapped skin text.
    void CalloutItem(std::string_view text, int tone);
    // Wrapped text in a skin ink (muted = dim).
    void TextItem(std::string_view text, ImU32 ink, bool wrap);
    // The icon button's box (kIconBox, field fill, 1 px frame; active or hovered = accent frame).
    void IconMark(ImDrawList* dl, const ImVec2& mn, const ImVec2& mx, bool active, bool hover, bool enabled);
    // Shader-compile pane paint (Skin.h CompilePaneFor).
    void DrawCompilePane(ImDrawList* dl, int skin, ImU32 hud, const Rc& pane, const Rc& band, const Rc& bar, const Rc& fill,
                         float centerX, float titleY, float statusY, float u, float line, float titleEm, float statusEm,
                         std::string_view title, std::string_view status, ImFont* regularFont = nullptr, ImFont* boldFont = nullptr);
}

namespace fusionui::modern::w {
    // The 14 px check box item (nav-enabled); a fold head's master takes the head accent. True when clicked.
    bool Check(const char* id, bool on, bool head = false, bool grey = false);
    // A bold label, then the check box.
    bool LabelledCheck(const char* label, const char* id, bool on);
    // ◀ VALUE ▶ chooser across width. Returns -1 when untouched, 0 for a step back, 1 for a step forward.
    // When canBack / canForward is false, the corresponding arrow is hidden and inert (boundary of non-wrapping lists).
    int Choice(const char* id, std::string_view value, float width, bool grey = false,
               bool canBack = true, bool canForward = true);
    // The reset mark as an item (nav-enabled). True when clicked.
    bool ResetButton(const char* id, bool live);
    // A page-list group head on the head bar: caret (open), CAPS name.
    void NavGroup(std::string_view name);
    // The same head as a fold: click toggles; returns the new open state.
    bool NavGroup(const char* id, std::string_view name, bool open);
    // A fold caret item on a card head at the cursor (kCheck square). True when clicked.
    bool FoldCaret(const char* id, bool open);
    // A sub-fold head inside a card (stock TreeNode for open state, keys and nav; skin caret + bold title painted).
    // Returns the TreeNode result: when true the caller draws the body and calls ImGui::TreePop().
    bool SubFold(const char* id, std::string_view title);
    // Hint bar key cap + bold label at (x, cy); returns the width used.
    float KeyHint(ImDrawList* dl, float x, float cy, std::string_view key, std::string_view label);
    float KeyHintWidth(std::string_view key, std::string_view label);
}
