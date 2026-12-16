#include "fusionui/Common.h"
#include "fusionui/GameStyle.h"
#include "core/StyleFonts.h"
#include "kit/CjkFontFiles.h"
#include "kit/TextFonts.h"
#include "fusionui/Paths.h"
#include "kit/Settings.h"
#include "client/InputMap.h"
#include "core/PadCursor.h"
#include "core/PadFamily.h"
#include "core/PadGlyphShape.h"
#include "kit/PadArt.h"
#include "kit/SamplerRun.h"
#include "fusionui/UiScale.h"

#include <imgui_internal.h>
#include <Windows.h>
#include <ShellScalingApi.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace fusionui::common {
    namespace {
        struct State {
            Fonts fonts;
            Fonts london;
            float uiScale = 1.0F;
            std::uint32_t device = FUSIONUI_DEVICE_KEYBOARD_MOUSE;
            ImU32 hud = IM_COL32(18, 255, 21, 255);
            std::function<void(float)> rebuild;
            std::optional<std::pair<ImVec2, ImVec2>> claim;
        };
        State& Current() { return ContextSlot<State>(); }

        float ReadFloat(const char* key, float fallback, float lo, float hi) {
            return std::clamp(static_cast<float>(settings::Shared().Load().GetFloat("Gamepad", key, fallback)), lo, hi);
        }

        bool PlayStation() { return core::CurrentPadFamily().load(std::memory_order_relaxed) == core::PadFamily::PlayStation; }

        // PlayStation face buttons are drawn as shapes (PadGlyph); the rest keep Xbox's layout under Sony's names.
        const char* LabelOf(std::uint32_t button) {
            if (PlayStation()) switch (button) {
            case FUSIONUI_PAD_A: case FUSIONUI_PAD_B: case FUSIONUI_PAD_X: case FUSIONUI_PAD_Y: return "";
            case FUSIONUI_PAD_LB: return "L1";
            case FUSIONUI_PAD_RB: return "R1";
            case FUSIONUI_PAD_LT: return "L2";
            case FUSIONUI_PAD_RT: return "R2";
            case FUSIONUI_PAD_BACK: return "SHARE";
            case FUSIONUI_PAD_START: return "OPTIONS";
            case FUSIONUI_PAD_LS: return "L3";
            case FUSIONUI_PAD_RS: return "R3";
            default: break;
            }
            switch (button) {
            case FUSIONUI_PAD_A: return "A";
            case FUSIONUI_PAD_B: return "B";
            case FUSIONUI_PAD_X: return "X";
            case FUSIONUI_PAD_Y: return "Y";
            case FUSIONUI_PAD_LB: return "LB";
            case FUSIONUI_PAD_RB: return "RB";
            case FUSIONUI_PAD_LT: return "LT";
            case FUSIONUI_PAD_RT: return "RT";
            case FUSIONUI_PAD_BACK: return "View";
            case FUSIONUI_PAD_START: return "Menu";
            case FUSIONUI_PAD_LS: return "LS";
            case FUSIONUI_PAD_RS: return "RS";
            case FUSIONUI_PAD_DPAD_UP: return "\xE2\x86\x91";
            case FUSIONUI_PAD_DPAD_DOWN: return "\xE2\x86\x93";
            case FUSIONUI_PAD_DPAD_LEFT: return "\xE2\x86\x90";
            case FUSIONUI_PAD_DPAD_RIGHT: return "\xE2\x86\x92";
            default: return "";
            }
        }

        float LabelWidth(float r, const char* label) {
            return ImGui::GetFont()->CalcTextSizeA(core::padglyph::kTextEm * r, FLT_MAX, 0.0F, label).x;
        }
    }

    std::filesystem::path WindowsFont(const wchar_t* name) {
        wchar_t windows[MAX_PATH]{};
        if (!::GetWindowsDirectoryW(windows, MAX_PATH)) ::GetEnvironmentVariableW(L"WINDIR", windows, MAX_PATH);
        return std::filesystem::path(windows) / "Fonts" / name;
    }

    namespace {
        // Every client context loads the same few files; read each once and lend the bytes to every atlas.
        // Never freed: atlases keep reading the data for as long as they live.
        const std::vector<char>* FontBytes(const std::filesystem::path& file) {
            static std::mutex mutex;
            static std::map<std::filesystem::path, std::unique_ptr<std::vector<char>>> cache;
            std::scoped_lock guard(mutex);
            auto& bytes = cache[file];
            if (!bytes) {
                std::ifstream stream(file, std::ios::binary);
                bytes = std::make_unique<std::vector<char>>(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
            }
            return bytes->empty() ? nullptr : bytes.get();
        }

        ImFont* AddFont(const std::filesystem::path& file, ImFontConfig config = {}) {
            const auto* bytes = FontBytes(file);
            if (!bytes) return nullptr;
            config.FontDataOwnedByAtlas = false;
            return ImGui::GetIO().Fonts->AddFontFromMemoryTTF(const_cast<char*>(bytes->data()), static_cast<int>(bytes->size()), 0.0F,
                                                             &config);
        }
    }

    ImFont* LoadFont(const std::filesystem::path& file, std::span<const FontMerge> merge) { return LoadFont(file, merge, 1.0F); }

    namespace {
        void MergeFonts(std::span<const FontMerge> merge) {
            for (const auto& extra : merge) {
                ImFontConfig config;
                config.MergeMode = true;
                config.GlyphOffset = extra.glyphOffset;
                AddFont(extra.file, config);
            }
        }
    }

    ImFont* LoadFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale) {
        ImFontConfig main;
        main.ExtraSizeScale = sizeScale;
        auto* font = AddFont(file, main);
        if (!font) return nullptr;
        MergeFonts(merge);
        return font;
    }

    const core::fontoverride::Choice& LaunchFont(core::fontoverride::Area area) {
        namespace fo = core::fontoverride;
        static const auto choices = [] {
            const auto doc = settings::Shared().Load();
            std::array<fo::Choice, fo::kAreas.size()> resolved;
            for (std::size_t i = 0; i < resolved.size(); ++i)
                resolved[i] = fo::Resolve(doc.GetString(gamestyle::kSection, fo::kAreas[i].file, ""), doc.GetFloat(gamestyle::kSection, fo::kAreas[i].scale, 1.0),
                                          fo::FontDir(AssetDir()), AssetDir() / "fonts");
            return resolved;
        }();
        const auto& choice = choices[static_cast<std::size_t>(area)];
        if (area == fo::Area::Headings && choice.name.empty()) return choices[static_cast<std::size_t>(fo::Area::Text)];
        return choice;
    }

    const core::fontoverride::Choice& LaunchFont() { return LaunchFont(core::fontoverride::Area::Text); }

    ImFont* LoadTextFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale) { return LoadTextFont(file, merge, sizeScale, false); }

    ImFont* LoadTextFont(const std::filesystem::path& file, std::span<const FontMerge> merge, float sizeScale, bool heading) {
        const auto& custom = LaunchFont(heading ? core::fontoverride::Area::Headings : core::fontoverride::Area::Text);
        if (custom.status != core::fontoverride::Status::Applied) return LoadFont(file, merge, sizeScale);
        ImFontConfig main;
        main.ExtraSizeScale = custom.scale;
        auto* font = AddFont(custom.file, main);
        if (!font) return LoadFont(file, merge, sizeScale);
        ImFontConfig under;
        under.MergeMode = true;
        under.ExtraSizeScale = sizeScale;
        AddFont(file, under);
        MergeFonts(merge);
        return font;
    }

    ImFont* LoadMonoFont(const std::filesystem::path& file, const std::filesystem::path& letters, float lettersScale, std::span<const FontMerge> merge) {
        auto* font = AddFont(file);
        if (!font) return nullptr;
        static constexpr ImWchar kSymbols[]{0x2190, 0xFFFF, 0};
        ImFontConfig under;
        under.MergeMode = true;
        under.ExtraSizeScale = lettersScale;
        under.GlyphExcludeRanges = kSymbols;
        AddFont(letters, under);
        MergeFonts(merge);
        return font;
    }

    ImFont* LoadTerminalFont(const std::filesystem::path& file, const std::filesystem::path& letters, float lettersScale, std::span<const FontMerge> merge) {
        const auto& custom = LaunchFont(core::fontoverride::Area::Terminal);
        if (custom.status != core::fontoverride::Status::Applied) return LoadMonoFont(file, letters, lettersScale, merge);
        ImFontConfig main;
        main.ExtraSizeScale = custom.scale;
        auto* font = AddFont(custom.file, main);
        if (!font) return LoadMonoFont(file, letters, lettersScale, merge);
        ImFontConfig under;
        under.MergeMode = true;
        AddFont(file, under);
        static constexpr ImWchar kSymbols[]{0x2190, 0xFFFF, 0};
        under.ExtraSizeScale = lettersScale;
        under.GlyphExcludeRanges = kSymbols;
        AddFont(letters, under);
        MergeFonts(merge);
        return font;
    }

    const Fonts& InitBaseContext(const std::filesystem::path& fontDir) {
        auto& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;
#ifdef NDEBUG
        io.ConfigDebugHighlightIdConflicts = false;
#endif
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        io.BackendFlags |= ImGuiBackendFlags_HasGamepad;
        // Roboto Condensed has no arrows, stars or box glyphs. Segoe UI Symbol supplies them on Windows. The shipped
        // Font Awesome Solid supplies the marks drawn by code point (Proton has no Segoe UI Symbol).
        const auto symbols = [&](bool bold) {
            std::vector<FontMerge> merge{FontMerge{WindowsFont(L"seguisym.ttf")},
                                         FontMerge{fontDir / "Font_Awesome_7_Free-Solid-900.otf", {0.0F, 0.5F}}};
            for (const auto& cjk : localization::CjkFontFiles(bold)) merge.push_back({fontDir / cjk});
            return merge;
        };
        const auto symbolsRegular = symbols(false), symbolsBold = symbols(true);
        auto& fonts = Current().fonts;
        fonts.regular = LoadTextFont(fontDir / "RobotoCondensed-Regular.ttf", symbolsRegular);
        fonts.bold = LoadTextFont(fontDir / "RobotoCondensed-Bold.ttf", symbolsBold, 1.0F, true);
        if (!fonts.regular) fonts.regular = io.Fonts->AddFontDefault();
        if (!fonts.bold) fonts.bold = fonts.regular;
        fonts.wide = LoadTextFont(fontDir / "Roboto-Regular.ttf", symbolsRegular);
        if (!fonts.wide) fonts.wide = fonts.regular;
        fonts.icons = LoadFont(fontDir / "Font_Awesome_7_Free-Solid-900.otf");
        // London's type at Roboto Condensed's em. Roboto Condensed supplies what it lacks (Railway has no ASCII
        // apostrophe or braces, and neither face has Cyrillic).
        const auto londonMerge = [&](bool bold) {
            auto merge = symbols(bold);
            merge.insert(merge.begin(), FontMerge{fontDir / (bold ? "RobotoCondensed-Bold.ttf" : "RobotoCondensed-Regular.ttf")});
            return merge;
        };
        auto& london = Current().london;
        london = fonts;
        if (auto* regular = LoadTextFont(fontDir / "Railway.otf", londonMerge(false), core::styles::kRailwayScale)) london.regular = regular;
        if (auto* bold = LoadTextFont(fontDir / "Cabin-Bold.ttf", londonMerge(true), core::styles::kCabinBoldScale, true)) london.bold = bold;
        return fonts;
    }

    const Fonts& CurrentFonts() { return gamestyle::LondonType() ? Current().london : Current().fonts; }

    void SetStyleRebuild(std::function<void(float)> rebuild) { Current().rebuild = std::move(rebuild); }

    void RebuildStyle() {
        auto& current = Current();
        if (!current.rebuild) return;
        // ScaleAllSizes compounds, so every rebuild starts from ImGui's defaults.
        ImGui::GetStyle() = ImGuiStyle();
        current.rebuild(current.uiScale);
    }

    void SetUiScale(float scale) {
        auto& current = Current();
        if (scale == current.uiScale) return;
        current.uiScale = scale;
        RebuildStyle();
    }

    float UiScale() { return Current().uiScale; }

    namespace {
        std::atomic<float> uiScaleOverride{uiscale::kAuto};
        std::atomic<std::uint32_t> monitorDpi{0};

        HWND ProcessWindow() {
            struct Search {
                DWORD pid;
                HWND found;
            } search{::GetCurrentProcessId(), nullptr};
            ::EnumWindows(
                [](HWND window, LPARAM param) -> BOOL {
                    auto& s = *reinterpret_cast<Search*>(param);
                    DWORD pid{};
                    ::GetWindowThreadProcessId(window, &pid);
                    if (pid != s.pid || !::IsWindowVisible(window) || ::GetWindow(window, GW_OWNER)) return TRUE;
                    s.found = window;
                    return FALSE;
                },
                reinterpret_cast<LPARAM>(&search));
            return search.found;
        }
    }

    void SetUiScaleOverride(float scale) { uiScaleOverride = uiscale::Sanitize(scale); }

    float ResolveUiScale(float displayHeight) {
        return uiscale::Resolve(uiScaleOverride.load(), displayHeight, monitorDpi.load());
    }

    void RefreshMonitorDpi() {
        const HWND window = ProcessWindow();
        if (!window) return;
        // Fallout4.exe is DPI-unaware, so its threads are always told 96; ask as a per-monitor-aware thread.
        const auto previous = ::SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        UINT dpiX{}, dpiY{};
        const HRESULT hr =
            ::GetDpiForMonitor(::MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), MDT_EFFECTIVE_DPI, &dpiX, &dpiY);
        if (previous) ::SetThreadDpiAwarenessContext(previous);
        monitorDpi = SUCCEEDED(hr) ? dpiX : 0;
    }
    std::uint32_t ActiveDevice() { return Current().device; }
    namespace {
        // Gamepad and joystick HID vendors, re-read at most every 2 s while a pad drives the UI (hot-plugging).
        void RefreshPadFamily() {
            static std::atomic<ULONGLONG> next{0};
            if (core::PadFamilyPinned()) return;
            const auto now = ::GetTickCount64();
            if (now < next.load(std::memory_order_relaxed)) return;
            next = now + 2000;
            if (const auto forced = core::PadFamilyNamed(settings::Shared().LoadShared()->GetString("Gamepad", "sPadGlyphs", "auto"))) {
                core::CurrentPadFamily() = *forced;
                return;
            }
            UINT count = 0;
            if (::GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0) return;
            std::vector<RAWINPUTDEVICELIST> devices(count);
            count = ::GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
            if (count == static_cast<UINT>(-1)) return;
            std::vector<std::uint16_t> vendors;
            for (UINT i = 0; i < count; ++i) {
                if (devices[i].dwType != RIM_TYPEHID) continue;
                RID_DEVICE_INFO info{.cbSize = sizeof(RID_DEVICE_INFO)};
                UINT size = sizeof(info);
                if (::GetRawInputDeviceInfoW(devices[i].hDevice, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1)) continue;
                // Generic Desktop page: 4 joystick, 5 gamepad.
                if (info.hid.usUsagePage == 1 && (info.hid.usUsage == 4 || info.hid.usUsage == 5))
                    vendors.push_back(static_cast<std::uint16_t>(info.hid.dwVendorId));
            }
            core::CurrentPadFamily() = core::PadFamilyFromVendors(vendors);
        }
    }

    void SetActiveDevice(std::uint32_t device) {
        Current().device = device;
        if (device == FUSIONUI_DEVICE_GAMEPAD) RefreshPadFamily();
    }
    void ClaimPointer(ImVec2 min, ImVec2 max) { Current().claim = {min, max}; }
    std::optional<std::pair<ImVec2, ImVec2>> TakePointerClaim() { return std::exchange(Current().claim, std::nullopt); }
    ImU32 HudColor() { return Current().hud; }
    void SetHudColor(ImU32 color) { Current().hud = color; }

    // ImGui keeps a nav focus for mouse users too (e.g. a newly focused window's first item); it only
    // shows while the nav cursor is visible.
    bool ItemNavFocused() { return ImGui::IsItemFocused() && GImGui->NavCursorVisible; }

    bool NavAdjust(float* value, float min, float max, float step) {
        if (!ImGui::IsItemFocused() || ImGui::IsItemActive()) return false;
        const ImGuiKey keys[]{ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadLStickLeft,
                              ImGuiKey_GamepadLStickRight};
        for (const auto key : keys) ImGui::SetItemKeyOwner(key);
        float delta = 0.0F;
        for (int i = 0; i < 4; ++i)
            if (ImGui::IsKeyPressed(keys[i], ImGuiInputFlags_Repeat, ImGui::GetItemID())) delta += i % 2 ? step : -step;
        if (delta == 0.0F) return false;
        *value = std::clamp(*value + delta * (max - min), min, max);
        return true;
    }

    void BindMipSampler(const ImDrawList*, const ImDrawCmd*);

    namespace {
        constexpr ImU32 kXboxFace[4]{pad::A, pad::B, pad::X, pad::Y};
        constexpr ImU32 kPlayStationFace[4]{IM_COL32(0x7C, 0xB2, 0xE8, 0xFF), IM_COL32(0xFF, 0x66, 0x66, 0xFF),
                                            IM_COL32(0xE5, 0x8C, 0xD9, 0xFF), IM_COL32(0x40, 0xE2, 0xA0, 0xFF)};

        ImU32 WithAlphaOf(ImU32 color, ImU32 ink) {
            const auto alpha = ((color >> IM_COL32_A_SHIFT & 0xFF) * (ink >> IM_COL32_A_SHIFT & 0xFF) + 127) / 255;
            return (color & ~IM_COL32_A_MASK) | alpha << IM_COL32_A_SHIFT;
        }

        ImU32 GlyphInk(std::uint32_t button, ImU32 ink) {
            return button > FUSIONUI_PAD_Y ? ink : WithAlphaOf((PlayStation() ? kPlayStationFace : kXboxFace)[button], ink);
        }

        // FusionUI.toml [Gamepad] sPadGlyphColors: "hud" (default) or "colored". Read once per DLL.
        bool PadGlyphsInHudColor() {
            static const bool hud = settings::Shared().Load().GetString("Gamepad", "sPadGlyphColors", "hud") != "colored";
            return hud;
        }

        const Texture* ArtOf(std::uint32_t button, float r, core::padglyph::Size& size) {
            const bool playstation = PlayStation();
            const auto* art = padart::Find(button, playstation, PadGlyphsInHudColor());
            if (art) size = core::padglyph::ArtSize(static_cast<float>(art->width), static_cast<float>(art->height), padart::FaceHeight(playstation), r);
            return art;
        }

        // Top and bottom of `label`'s ink at `size` below the line top, so capitals centre whatever the font's ascent;
        // top > bottom when nothing draws.
        std::pair<float, float> InkSpan(ImFont* font, float size, const char* label) {
            auto* baked = font->GetFontBaked(size);
            float top = FLT_MAX, bottom = -FLT_MAX;
            for (const char* p = label; *p;) {
                unsigned int ch = 0;
                p += ImTextCharFromUtf8(&ch, p, nullptr);
                if (const auto* g = baked->FindGlyph(static_cast<ImWchar>(ch))) {
                    top = std::min(top, g->Y0);
                    bottom = std::max(bottom, g->Y1);
                }
            }
            return {top, bottom};
        }

        struct Lettering {
            ImFont* font;
            float size, width, top, bottom;
        };

        Lettering LetteringOf(std::uint32_t button, core::padglyph::Size art) {
            namespace glyph = core::padglyph;
            auto* font = CurrentFonts().bold ? CurrentFonts().bold : ImGui::GetFont();
            const char* label = LabelOf(button);
            constexpr float kProbe = 64.0F;
            const auto [probeTop, probeBottom] = InkSpan(font, kProbe, label);
            const float size = glyph::LabelFontSize(art, (probeBottom - probeTop) / kProbe,
                                                    font->CalcTextSizeA(kProbe, FLT_MAX, 0.0F, label).x / kProbe, glyph::StretchesToLabel(button));
            if (size <= 0) return {font, 0, 0, 0, 0};
            const auto [top, bottom] = InkSpan(font, size, label);
            return {font, size, font->CalcTextSizeA(size, FLT_MAX, 0.0F, label).x, top, bottom};
        }

        float ArtWidth(std::uint32_t button, core::padglyph::Size art) {
            namespace glyph = core::padglyph;
            return PlayStation() && glyph::StretchesToLabel(button) ? glyph::LabelBoxWidth(art, LetteringOf(button, art).width) : art.width;
        }
    }

    float PadGlyphWidth(float r, std::uint32_t button) {
        if (button >> 8 && IsPadGlyph(button)) return PadGlyphWidth(r, (button >> 8) - 1) + r + PadGlyphWidth(r, button & 0xFF);
        if (core::padglyph::Size size{}; ArtOf(button, r, size)) return ArtWidth(button, size);
        return core::padglyph::Width(core::padglyph::ShapeOf(button), r, LabelWidth(r, LabelOf(button)));
    }

    void PadGlyphLayer(ImDrawList* list, ImVec2 c, float r, std::uint32_t button, ImU32 ink, bool shadow) {
        if (!shadow) PadGlyph(list, c, r, button, ink);
        else if (button <= FUSIONUI_PAD_Y) list->AddCircleFilled(c, r, ink);
    }

    void PadGlyph(ImDrawList* list, ImVec2 c, float r, std::uint32_t button, ImU32 ink) {
        namespace glyph = core::padglyph;
        if (button >> 8 && IsPadGlyph(button)) {
            const std::uint32_t first = (button >> 8) - 1, second = button & 0xFF;
            const float w1 = PadGlyphWidth(r, first), w2 = PadGlyphWidth(r, second), left = c.x - (w1 + r + w2) / 2;
            PadGlyph(list, {left + w1 / 2, c.y}, r, first, ink);
            const float x = left + w1 + r / 2, arm = r * 0.3F, stroke = glyph::Stroke(r);
            list->AddLine({x - arm, c.y}, {x + arm, c.y}, ink, stroke);
            list->AddLine({x, c.y - arm}, {x, c.y + arm}, ink, stroke);
            PadGlyph(list, {left + w1 + r + w2 / 2, c.y}, r, second, ink);
            return;
        }
        if (glyph::Size art{}; const auto* texture = ArtOf(button, r, art)) {
            // The PlayStation art keeps its own colours (its light parts take `ink` in HUD colour mode); the white Xbox
            // art takes the glyph's.
            const bool hudLight = PlayStation() && PadGlyphsInHudColor();
            const ImU32 tint = PlayStation() ? WithAlphaOf(IM_COL32_WHITE, ink) : GlyphInk(button, ink);
            // The quad covers the texture's transparent padding too, so the ink's anti-aliased edge stays inside it.
            const float half = ArtWidth(button, art) / 2, texel = art.width / static_cast<float>(texture->width);
            const int padW = glyph::PaddedExtent(texture->width), padH = glyph::PaddedExtent(texture->height);
            const float left = c.x - half - glyph::PadOffset(texture->width) * texel,
                        right = c.x + half + (padW - glyph::PadOffset(texture->width) - texture->width) * texel,
                        top = c.y - art.height / 2 - glyph::PadOffset(texture->height) * texel, bottom = top + padH * texel;
            kit::BeginSampler(list, &BindMipSampler);
            if (half > art.width / 2) {
                const float capL = left + padW * texel / 2, capR = right - padW * texel / 2;
                list->AddImage(texture->Id(), {left, top}, {capL, bottom}, {0, 0}, {0.5F, 1}, tint);
                list->AddImage(texture->Id(), {capL, top}, {capR, bottom}, {0.5F, 0}, {0.5F, 1}, tint);
                list->AddImage(texture->Id(), {capR, top}, {right, bottom}, {0.5F, 0}, {1, 1}, tint);
            } else {
                list->AddImage(texture->Id(), {left, top}, {right, bottom}, {0, 0}, {1, 1}, tint);
            }
            // The mask shares the art's canvas: three slices like the art (the middle is empty unless the box stretches).
            if (const auto* light = hudLight ? padart::HudLight(button) : nullptr) {
                const float capL = left + padW * texel / 2, capR = right - padW * texel / 2;
                list->AddImage(light->Id(), {left, top}, {capL, bottom}, {0, 0}, {0.5F, 1}, ink);
                list->AddImage(light->Id(), {capL, top}, {capR, bottom}, {0.5F, 0}, {0.5F, 1}, ink);
                list->AddImage(light->Id(), {capR, top}, {right, bottom}, {0.5F, 0}, {1, 1}, ink);
            }
            kit::EndSampler(list, &BindMipSampler);
            if (PlayStation() && glyph::LetteredPlayStationArt(button))
                if (const auto label = LetteringOf(button, art); label.size > 0 && label.top <= label.bottom)
                    list->AddText(label.font, label.size, {c.x - label.width / 2, c.y - (label.top + label.bottom) / 2},
                                  hudLight ? ink : tint, LabelOf(button));
            return;
        }
        ink = GlyphInk(button, ink);
        const auto shape = glyph::ShapeOf(button);
        const char* label = LabelOf(button);
        const float stroke = glyph::Stroke(r);
        if (shape == glyph::Shape::Circle) list->AddCircle(c, r - stroke / 2, ink, 0, stroke);
        else {
            const float half = glyph::Width(shape, r, LabelWidth(r, label)) / 2, inset = stroke / 2;
            list->AddRect({c.x - half + inset, c.y - r + inset}, {c.x + half - inset, c.y + r - inset}, ink, glyph::Rounding(shape, r),
                          shape == glyph::Shape::Trigger ? ImDrawFlags_RoundCornersTop : ImDrawFlags_None, stroke);
        }
        if (button <= FUSIONUI_PAD_Y && PlayStation()) {
            const float s = r * 0.45F, w = stroke;
            switch (button) {
            case FUSIONUI_PAD_A:
                list->AddLine({c.x - s, c.y - s}, {c.x + s, c.y + s}, ink, w);
                list->AddLine({c.x - s, c.y + s}, {c.x + s, c.y - s}, ink, w);
                break;
            case FUSIONUI_PAD_B: list->AddCircle(c, s, ink, 0, w); break;
            case FUSIONUI_PAD_X: list->AddRect({c.x - s * 0.85F, c.y - s * 0.85F}, {c.x + s * 0.85F, c.y + s * 0.85F}, ink, 0, 0, w); break;
            default: list->AddTriangle({c.x, c.y - s}, {c.x + s, c.y + s * 0.75F}, {c.x - s, c.y + s * 0.75F}, ink, w); break;
            }
            return;
        }
        auto* font = ImGui::GetFont();
        const float size = glyph::kTextEm * r * glyph::TextScale(shape, r, LabelWidth(r, label));
        const auto [top, bottom] = InkSpan(font, size, label);
        if (top > bottom) return;
        const float width = font->CalcTextSizeA(size, FLT_MAX, 0.0F, label).x;
        list->AddText(font, size, {c.x - width / 2, c.y - (top + bottom) / 2}, ink, label);
    }

    bool PadPressed(std::uint32_t button) {
        return button != kNoPad && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
               ImGui::IsKeyPressed(client::KeyFromPad(button & ~kPadGlyphOnly), false);
    }

    namespace {
        constexpr float kMinPointerMultiplier = 0.5F, kMaxPointerMultiplier = 4.0F;
        std::atomic<float> pointerMultiplier{0.0F};
    }

    float PointerMultiplier() {
        if (pointerMultiplier.load() == 0.0F) RefreshPointerMultiplier();
        return pointerMultiplier.load();
    }

    void RefreshPointerMultiplier() {
        pointerMultiplier = ReadFloat("fPointerMultiplier", core::kDefaultPointerMultiplier, kMinPointerMultiplier, kMaxPointerMultiplier);
    }

    void SetPointerMultiplier(float multiplier) {
        multiplier = std::clamp(multiplier, kMinPointerMultiplier, kMaxPointerMultiplier);
        pointerMultiplier = multiplier;
        settings::Shared().Update([&](auto& document) {
            document.Set("Gamepad", "fPointerMultiplier", std::round(multiplier * 100.0) / 100.0);
        });
    }

    const PadTuningValues& PadTuning() {
        static const PadTuningValues values = [] {
            PadTuningValues v;
            v.deadzone = ReadFloat("fDeadzone", v.deadzone, 0.0F, 0.9F);
            v.cursorSpeed = ReadFloat("fCursorSpeed", v.cursorSpeed, 100.0F, 5000.0F);
            v.panSpeed = ReadFloat("fPanSpeed", v.panSpeed, 100.0F, 5000.0F);
            v.exponent = ReadFloat("fExponent", v.exponent, 0.5F, 3.0F);
            return v;
        }();
        return values;
    }
}
