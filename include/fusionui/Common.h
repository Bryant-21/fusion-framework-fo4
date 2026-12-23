#pragma once
#include "fusionui/Abi.h"
#include "fusionui/CssFilter.h"
#include "fusionui/Texture.h"

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <unordered_map>

namespace fusionui {
    // Whether this plugin was compiled with the ImGui headers FusionFramework.dll was built with. Call it once, after
    // require::Check passes and before Register; when it is false, register nothing: its ImGui structs differ from the DLL's.
    inline bool ImGuiMatches() {
        return ImGui::DebugCheckVersionAndDataLayout(IMGUI_VERSION, sizeof(ImGuiIO), sizeof(ImGuiStyle), sizeof(ImVec2),
                                                     sizeof(ImVec4), sizeof(ImDrawVert), sizeof(ImDrawIdx));
    }
}

namespace fusionui::common {
    // Per-ImGui-context storage: ImFont pointers belong to one context's atlas, and one DLL may own
    // several clients. One slot per type.
    template <class T>
    T& ContextSlot() {
        static std::unordered_map<ImGuiContext*, T> byContext;
        return byContext[ImGui::GetCurrentContext()];
    }

    struct Fonts {
        ImFont* regular{};
        ImFont* bold{};
        ImFont* wide{};   // Roboto (not condensed): tile labels and keyboard key names
        ImFont* icons{};  // Font Awesome 7 Free Solid, not merged: fusionui/Icons.h glyph fallbacks
    };

    // Sets the io flags every FusionUI view needs (no ini, keyboard + gamepad nav) and loads Roboto
    // Condensed from `fontDir` with Segoe UI Symbol merged in (falls back to ImGui's default font).
    // The client runtime calls it once per context; styles reuse these fonts.
    const Fonts& InitBaseContext(const std::filesystem::path& fontDir);
    // The context's fonts; London's type for regular and bold while fusionui/GameStyle.h LondonType().
    const Fonts& CurrentFonts();
    struct FontMerge {
        std::filesystem::path file;
        ImVec2 glyphOffset{};
    };
    // One TTF/OTF plus glyph fonts merged into it (missing merge files are skipped). Null when `file`
    // is missing.
    ImFont* LoadFont(const std::filesystem::path& file, std::span<const FontMerge> merge = {});
    // The same with `file`'s glyphs `sizeScale` times larger at a given font size (ImFontConfig::ExtraSizeScale), its
    // line height unchanged.
    ImFont* LoadFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale);
    std::filesystem::path WindowsFont(const wchar_t* name);

    // The style a context uses registers how to rebuild itself from ImGui defaults at a UI scale; a
    // scale change rebuilds only that style. The last registration wins.
    void SetStyleRebuild(std::function<void(float uiScale)> rebuild);
    void RebuildStyle();

    // The UI scale every FusionUI view sizes from; the client runtime sets it each frame to
    // ResolveUiScale(display height) (1 for clients that turn scaleWithResolution off).
    void SetUiScale(float scale);
    float UiScale();
    // Auto (0, the default) follows the Windows display scale of the game's monitor (dpi / 96, at least
    // 1), or display height / 1080 while the DPI is unknown. Any other value is a manual scale for every
    // context of this DLL, clamped to [0.5, 3].
    void SetUiScaleOverride(float scale);
    float ResolveUiScale(float displayHeight);
    // Re-reads the effective DPI of the game window's monitor. The client runtime calls it when a context
    // is created and when a client gains focus; never per frame.
    void RefreshMonitorDpi();
    // Device whose buttons to show (FUSIONUI_DEVICE_*), by the Button prompts setting; FrameContext::device is the one in use.
    std::uint32_t ActiveDevice();
    void SetActiveDevice(std::uint32_t device);
    // The player's HUD color from the game (FO4 default green until the host sends one); the client
    // runtime sets it each frame. The cursor, the on-screen keyboard and the fo4 style use it.
    ImU32 HudColor();
    void SetHudColor(ImU32 color);
    // A clickable (a hint button) is under the cursor, in display pixels. An overlay gets mouse buttons only for a
    // press inside the rect it claimed last frame; modals get every press anyway. The client runtime takes it each frame.
    void ClaimPointer(ImVec2 min, ImVec2 max);
    std::optional<std::pair<ImVec2, ImVec2>> TakePointerClaim();

    bool ItemNavFocused();
    // For a focused (not active) slider-like item: D-pad / left stick left-right move `value` by
    // `step` of the range without pressing A first. Call right after the item.
    bool NavAdjust(float* value, float min, float max, float step);

    inline constexpr std::uint32_t kNoPad = 0xFFFFFFFFu;
    // OR into a Button's padButton to show the glyph without pressing the button: for buttons whose
    // pad button the view already handles globally.
    inline constexpr std::uint32_t kPadGlyphOnly = 0x80000000u;
    // A chord as a hint's padButton: hold `first`, then press `second` (both FUSIONUI_PAD_*). PadGlyph draws the two glyphs
    // with a plus between, so a hint bar shows it wherever it shows one button (IsPadGlyph).
    constexpr std::uint32_t PadChord(std::uint32_t first, std::uint32_t second) { return (first + 1) << 8 | second; }
    // A padButton PadGlyph draws: one FUSIONUI_PAD_* button or a PadChord of two.
    constexpr bool IsPadGlyph(std::uint32_t pad) { return (pad & 0xFF) < FUSIONUI_PAD_COUNT && (pad >> 8) <= FUSIONUI_PAD_COUNT; }
    namespace pad {
        inline constexpr ImU32 A = IM_COL32(0x92, 0xD4, 0x77, 0xFF);
        inline constexpr ImU32 B = IM_COL32(0xFF, 0x89, 0x7E, 0xFF);
        inline constexpr ImU32 X = IM_COL32(0x8A, 0xCA, 0xFF, 0xFF);
        inline constexpr ImU32 Y = IM_COL32(0xF5, 0xCB, 0x5B, 0xFF);
    }
    // Controller button glyph, its face button 2 * radius tall. It uses the shipped Xbox or PlayStation art
    // (AssetDir()/pads). Face buttons keep their controller's colours and the rest of the Xbox art is drawn in `ink`,
    // which also sets the alpha. FusionUI.toml [Gamepad] sPadGlyphColors = "hud" (default) instead draws the PlayStation
    // art's light parts and labels in `ink` over its dark body. "colored" keeps the controller's colours. Until the art
    // is loaded it draws the button's shape: a circle for A/B/X/Y and the sticks, a stadium, a trigger tab or a box with
    // its name.
    void PadGlyph(ImDrawList* list, ImVec2 center, float radius, std::uint32_t padButton, ImU32 ink = IM_COL32(0xFF, 0xFF, 0xCB, 0xFF));
    // One layer of a shadowed PadGlyph. The art's letter is cut out and keeps its own colours, so a shadow drawn as a second
    // glyph would show through it: a face button's is a plain disc, the others cast none.
    void PadGlyphLayer(ImDrawList* list, ImVec2 center, float radius, std::uint32_t padButton, ImU32 ink, bool shadow);
    float PadGlyphWidth(float radius, std::uint32_t padButton);
    bool PadPressed(std::uint32_t padButton);

    // Pointer, tip at `tip`: the traced cursor picked with SetCursorIcon (its "<key>.outline" layer drawn dark
    // under it when the pack has one), else a hand-drawn arrowhead.
    void DrawGameCursor(ImDrawList* list, ImVec2 tip, ImU32 color, float scale);
    // Font Awesome stand-in for ImGui's bitmap resize/move/text/hand/not-allowed cursors, hotspot at `pos`;
    // wait/progress are the game pointer with a spinner.
    // False for shapes it has no glyph for, or when the modern fonts are not loaded.
    bool DrawShapeCursor(ImDrawList* list, ImGuiMouseCursor shape, ImVec2 pos, ImU32 color, float scale);
    // The mod's default cursor: "cursor" (optional fo76 pack), "fo4.cursor", "skyrim.cursor", ... when shipped.
    // Empty picks the hand-drawn arrowhead. Appearance can override this choice or follow the game theme.
    void SetCursorIcon(std::string_view key);
    // The player's cursor size, multiplying `scale` inside DrawGameCursor and DrawShapeCursor: FusionUI.toml
    // [Style] fCursorScale (default 1.0). Cached like PointerMultiplier and re-read when a view gains focus.
    inline constexpr float kMinCursorScale = 0.5F, kMaxCursorScale = 3.0F;
    float CursorScale();
    void RefreshCursorScale();
    void SetCursorScale(float scale, bool save = true);  // save = false previews it while a slider is dragged
    // FusionUI.toml [Style] sFont / fFontScale: heading, font list, size slider and status. Every settings page that
    // offers the font draws this one, so they all save the same keys.
    void FontPicker();
    // A whole texture with the Pip-Boy screen look: dark grayscale, screen-tinted toward `shadow` and
    // `dim` toward the image edges.
    void DrawPipBoyImage(ImDrawList* list, const Texture& texture, ImVec2 min, ImVec2 max, ImU32 shadow, ImU32 dim,
                         float alpha = 1.0F);
    // A whole texture through a CSS filter chain (fusionui/CssFilter.h), up to 8 steps.
    void DrawFilteredImage(ImDrawList* list, const Texture& texture, ImVec2 min, ImVec2 max,
                           std::span<const css::ColorMatrix> steps, float alpha = 1.0F);
    void DrawColorizedImage(ImDrawList* list, const Texture& texture, ImVec2 min, ImVec2 max, float alpha = 1.0F);
    struct CrtOptions {
        bool screen = false;    // scanlines, aperture grille, slight colour fringing, glow, grain, rare line slips
        bool curved = false;    // bent glass
        bool flicker = false;   // gentle phosphor shimmer and a faint rolling refresh band
    };
    // An old CRT over everything already drawn in [min, max]; each option works alone. It copies the
    // render target, so call it last in the frame (anything drawn after it, such as the cursor, stays crisp).
    void DrawCrtEffect(ImDrawList* list, ImVec2 min, ImVec2 max, const CrtOptions& options);
    // Drops the shared D3D objects; the client runtime calls it on device loss.
    void ReleaseDeviceObjects();

    struct PadTuningValues {
        float deadzone = 0.2F, cursorSpeed = 800.0F, panSpeed = 1000.0F, exponent = 1.0F;
    };
    // Data/F4SE/Plugins/FusionUI.toml, section [Gamepad], keys fDeadzone, fCursorSpeed, fPanSpeed,
    // fExponent. Read once; missing file or keys keep the defaults.
    const PadTuningValues& PadTuning();
    // Controller pointer speed multiplier shared by every FusionUI view; the map's Cursor speed option sets
    // it. FusionUI.toml [Gamepad] fPointerMultiplier (default 1.5). Each DLL caches it, so views re-read it
    // when they gain focus to pick up a change made in another mod's menu.
    float PointerMultiplier();
    void RefreshPointerMultiplier();
    void SetPointerMultiplier(float multiplier);
}
