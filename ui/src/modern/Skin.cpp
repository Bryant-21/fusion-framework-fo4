#include "fusionui/modern/SkinWidgets.h"

#include "client/SettingsHelp.h"
#include "core/FrameBacking.h"
#include "core/StyleFonts.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/modern/Theme.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <type_traits>
#include <utility>
#include <vector>

// The menu skins' paint and items (Skin.h numbers). The skin state lives here, in FusionFramework.dll only, and is
// reached through these functions, so every client and every widget reads the same frame's skin.
namespace fusionui::modern::w::skin {
    namespace {
        struct State {
            Palette p{};
            bool active = false;
            bool fo4 = true;
            float s = 1.0F;
            int colours = 0;
            int vars = 0;
            int order = 0;  // first window Begin order under PushStyle (its scroll bars are painted at PopStyle)
            // the counts an inner PushStyle replaced (a page skinned inside the skinned settings menu), back at its PopStyle
            struct Counts { int colours, vars, order; };
            std::vector<Counts> outer;
        };
        State& Cur() {
            static State state;
            return state;
        }
    }

    namespace {
        void ApplyPicked(Palette& p) {
            using uicolors::Role;
            constexpr Col black = Rgba(0, 0, 0);
            const bool solidBand = ChA(p.band) == 255;
            if (const Col main = uicolors::Picked(Role::Main); main && p.look == Look::Fo76) {
                p.text = main;
                p.dim = Mix(black, main, 0.62F);
                p.faint = WithA(main, ChA(p.faint));
                p.edge = WithA(main, ChA(p.edge));
                p.railLine = WithA(main, ChA(p.railLine));
                p.band = p.accent = p.scrollThumb = p.keyLine = fo76::theme::HudTint(kBandGold, main);
                p.bandLight = fo76::theme::HudTint(kBandLight, main);
            }
            if (const Col picked = uicolors::Picked(Role::Highlight)) {
                p.accent = p.scrollThumb = p.keyLine = picked;
                p.band = WithA(picked, ChA(p.band));
                p.bandLight = p.look == Look::Fo76 ? Mix(picked, Rgba(255, 255, 255), 0.35F) : p.band;
                if (p.sel) p.sel = ChA(p.sel) == 255 ? Mix(black, picked, 0.36F) : WithA(picked, ChA(p.sel));
                if (solidBand) p.inkOnSel = uicolors::OnHighlight(p.inkOnSel);
                p.onAccent = uicolors::OnHighlight(p.onAccent);
            }
            if (const Col picked = uicolors::Picked(Role::Background)) {
                const Col deep = Mix(WithA(picked, 255), black, 0.35F);
                p.glass = theme::Backdrop(p.glass);
                p.sideGlass = theme::Backdrop(p.sideGlass);
                p.bg = WithA(picked, 255);
                for (Col* fill : {&p.field, &p.headBar, &p.numberBg, &p.keyGlass, &p.scrollFill}) *fill = WithA(deep, ChA(*fill));
            }
        }
    }

    void Begin(int skin, ImU32 hud) {
        auto& c = Cur();
        c.p = For(skin, hud);
        ApplyPicked(c.p);
        c.fo4 = SanitizeSkin(skin) == 0;
        c.s = theme::Px(1.0F);
        c.active = true;
        MarkCursorFrame(c.fo4);
    }
    void Begin(ImU32 hud) {
        const auto look = LookFor(theme::CurrentAppearance().family);
        if (look == Look::Fo4 || look == Look::Fo76) {
            Begin(look == Look::Fo4 ? 0 : 1, hud);
            return;
        }
        auto& c = Cur();
        c.p = look == Look::Themed
                  ? FromTheme({theme::Background, theme::Input, theme::Text, theme::Accent, theme::OnAccent, theme::Faint, theme::Error})
                  : ForLook(look, hud);
        if (look != Look::Themed) ApplyPicked(c.p);
        c.fo4 = false;
        c.s = theme::Px(1.0F);
        c.active = true;
    }
    int ThemeSkin() { return theme::CurrentAppearance().family == theme::Family::Fallout4 ? 0 : 1; }
    void End() { Cur().active = false; }
    bool Active() { return Cur().active; }
    const Palette& P() { return Cur().p; }
    bool Fo4() { return Cur().fo4; }
    float S(float v) { return v * Cur().s; }

    void PushStyle() {
        const auto& p = P();
        const bool fo4 = Fo4();
        const auto v = [](ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); };
        const std::pair<ImGuiCol, ImU32> colours[] = {
            {ImGuiCol_WindowBg, 0}, {ImGuiCol_ChildBg, 0}, {ImGuiCol_Border, 0},
            {ImGuiCol_PopupBg, (p.bg & 0x00FFFFFFu) | 0xF0000000u}, {ImGuiCol_Text, p.text}, {ImGuiCol_TextDisabled, p.dim},
            {ImGuiCol_FrameBg, p.field}, {ImGuiCol_FrameBgHovered, p.field}, {ImGuiCol_FrameBgActive, p.field},
            {ImGuiCol_SliderGrab, p.accent}, {ImGuiCol_SliderGrabActive, p.accent}, {ImGuiCol_CheckMark, p.text},
            {ImGuiCol_Button, fo4 ? p.field : p.bg}, {ImGuiCol_ButtonHovered, p.faint}, {ImGuiCol_ButtonActive, p.edge},
            {ImGuiCol_Header, 0}, {ImGuiCol_HeaderHovered, fo4 || !p.headBar ? p.faint : p.headBar},
            {ImGuiCol_HeaderActive, fo4 ? p.sel : p.headBar ? p.headBar : p.faint},
            {ImGuiCol_ScrollbarBg, 0}, {ImGuiCol_ScrollbarGrab, 0}, {ImGuiCol_ScrollbarGrabHovered, 0}, {ImGuiCol_ScrollbarGrabActive, 0},
            {ImGuiCol_Separator, fo4 ? p.line : p.rowSep}, {ImGuiCol_TableRowBg, 0}, {ImGuiCol_TableRowBgAlt, 0},
            {ImGuiCol_TableBorderLight, 0}, {ImGuiCol_TableBorderStrong, 0}, {ImGuiCol_TextSelectedBg, p.faint},
            // window chrome: the resize grip shows only while used, keyboard/gamepad cursor and text caret in the skin's ink
            {ImGuiCol_ResizeGrip, 0}, {ImGuiCol_ResizeGripHovered, p.faint}, {ImGuiCol_ResizeGripActive, p.edge},
            {ImGuiCol_InputTextCursor, p.text}, {ImGuiCol_NavCursor, p.accent}, {ImGuiCol_TextLink, p.accent},
        };
        for (const auto& [col, value] : colours) ImGui::PushStyleColor(col, v(value));
        const std::pair<ImGuiStyleVar, float> vars[] = {
            {ImGuiStyleVar_FrameRounding, 0}, {ImGuiStyleVar_ChildRounding, 0}, {ImGuiStyleVar_GrabRounding, 0},
            {ImGuiStyleVar_ScrollbarRounding, 0}, {ImGuiStyleVar_PopupRounding, 0}, {ImGuiStyleVar_ChildBorderSize, 0},
            {ImGuiStyleVar_WindowRounding, 0}, {ImGuiStyleVar_WindowBorderSize, 0},
            {ImGuiStyleVar_GrabMinSize, S(kThumbW)}, {ImGuiStyleVar_ScrollbarSize, S(kScrollW)}, {ImGuiStyleVar_ScrollbarPadding, 0},
        };
        for (const auto& [var, value] : vars) ImGui::PushStyleVar(var, value);
        Cur().outer.push_back({Cur().colours, Cur().vars, Cur().order});
        Cur().colours = static_cast<int>(std::size(colours));
        Cur().vars = static_cast<int>(std::size(vars));
        Cur().order = ImGui::GetCurrentContext()->WindowsActiveCount;
    }
    void ScrollMark(ImDrawList* dl, const ScrollPlaces& r) {
        const auto& p = P();
        Box(dl, r.track.x0, r.track.y0, r.track.x1, r.track.y1, p.scrollFill);
        Frame1(dl, r.track.x0, r.track.y0, r.track.x1, r.track.y1, p.scrollEdge);
        Box(dl, r.line.x0, r.line.y0, r.line.x1, r.line.y1, p.scrollLine);
        Box(dl, r.thumb.x0, r.thumb.y0, r.thumb.x1, r.thumb.y1, p.scrollThumb);
    }
    void PopStyle() {
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        for (ImGuiWindow* win : g.Windows) {
            if (!win || win->LastFrameActive != g.FrameCount || win->Hidden || !win->ScrollbarY ||
                win->BeginOrderWithinContext < Cur().order)
                continue;
            const ImRect bb = ImGui::GetWindowScrollbarRect(win, ImGuiAxis_Y);
            const float visible = win->InnerRect.Max.y - win->InnerRect.Min.y;
            const float contents = win->ContentSize.y + win->WindowPadding.y * 2.0F;
            const auto r = Scroll(bb.Min.x, bb.Min.y, bb.Max.y, visible, contents, win->Scroll.y, g.Style.GrabMinSize, Cur().s);
            // a child scrolled partly out of its parent keeps its bar inside the parent's clip
            ImRect clip = bb;
            clip.ClipWithFull(win->OuterRectClipped);
            win->DrawList->PushClipRect(clip.Min, clip.Max, false);
            ScrollMark(win->DrawList, r);
            win->DrawList->PopClipRect();
        }
        ImGui::PopStyleVar(Cur().vars);
        ImGui::PopStyleColor(Cur().colours);
        auto& c = Cur();
        if (c.outer.empty()) return;
        c.colours = c.outer.back().colours;
        c.vars = c.outer.back().vars;
        c.order = c.outer.back().order;
        c.outer.pop_back();
    }

    void Box(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c) {
        if (c) dl->AddRectFilled({R(x0), R(y0)}, {R(x1), R(y1)}, c);
    }
    void Frame1(ImDrawList* dl, float x0, float y0, float x1, float y1, ImU32 c) {
        const float o = S(1);
        Box(dl, x0, y0, x1, y0 + o, c);
        Box(dl, x0, y1 - o, x1, y1, c);
        Box(dl, x0, y0 + o, x0 + o, y1 - o, c);
        Box(dl, x1 - o, y0 + o, x1, y1 - o, c);
    }

    ImFont* Font(bool bold) {
        const auto& f = theme::CurrentFonts();
        return bold && f.bold ? f.bold : f.body;
    }
    float Px(float css, bool bold) {
        using theme::Family;
        const auto look = P().look;
        const float em = look == Look::Skyrim      ? core::styles::FontEm(Family::Skyrim, bold)
                         : look == Look::Starfield ? core::styles::FontEm(Family::Starfield, bold)
                         : look == Look::Classic   ? core::styles::FontEm(Family::NewVegas, bold)
                                                   : kEm;
        return R(S(css) * em);
    }
    float TextW(float css, std::string_view t, bool bold, float spacing) {
        int n = 0;
        for (const char ch : t) n += (ch & 0xC0) != 0x80 ? 1 : 0;
        return Font(bold)->CalcTextSizeA(Px(css, bold), FLT_MAX, 0, t.data(), t.data() + t.size()).x +
               S(spacing) * static_cast<float>(std::max(0, n - 1));
    }
    std::string Caps(std::string_view t) {
        std::string s(t);
        if (!Capitals(P().look)) return s;
        for (std::size_t i = 0; i < s.size(); ++i) {
            auto& ch = s[i];
            if (ch >= 'a' && ch <= 'z') ch = static_cast<char>(ch - 'a' + 'A');
            // Two-byte UTF-8: Latin with accents and Cyrillic.
            const auto lead = static_cast<unsigned char>(ch);
            if (lead < 0xC3 || lead > 0xD1 || i + 1 >= s.size()) continue;
            const unsigned lower = (lead & 0x1Fu) << 6 | (static_cast<unsigned char>(s[i + 1]) & 0x3Fu);
            unsigned upper = lower;
            if (lower >= 0xE0 && lower <= 0xFE && lower != 0xF7) upper -= 0x20;
            else if (lower == 0xFF) upper = 0x178;
            else if ((lower >= 0x139 && lower <= 0x148) || (lower >= 0x179 && lower <= 0x17E)) upper -= lower % 2 == 0;
            else if (lower >= 0x100 && lower <= 0x177 && lower != 0x131 && lower != 0x138) upper -= lower % 2;
            else if (lower >= 0x430 && lower <= 0x44F) upper -= 0x20;
            else if (lower >= 0x450 && lower <= 0x45F) upper -= 0x50;
            ch = static_cast<char>(0xC0 | upper >> 6);
            s[++i] = static_cast<char>(0x80 | (upper & 0x3F));
        }
        return s;
    }
    void Words(ImDrawList* dl, float x0, float cy, float css, std::string_view t, ImU32 ink, bool bold, Al al, float spacing, bool edge) {
        ImFont* f = Font(bold);
        const float px = Px(css, bold);
        const float w = TextW(css, t, bold, spacing);
        const float x = al == Al::Centre ? x0 - w / 2 : al == Al::Right ? x0 - w : x0;
        const ImFontGlyph* h = f->GetFontBaked(px)->FindGlyph('H');
        const float y = R(cy - (h ? (h->Y0 + h->Y1) / 2 : px / 2));
        const char* b = t.data();
        const char* e = b + t.size();
        for (int pass = edge ? 0 : 2; pass < 3; ++pass) {
            const float off = pass == 0 ? S(kEdge2) : pass == 1 ? S(kEdge1) : 0.0F;
            const ImU32 col = pass == 0 ? P().e2 : pass == 1 ? P().e1 : ink;
            if (spacing == 0) {
                dl->AddText(f, px, {R(x) + off, y + off}, col, b, e);
                continue;
            }
            int i = 0;
            for (const char* q = b; q < e; ++i) {
                const char* n = q + 1;
                while (n < e && (*n & 0xC0) == 0x80) ++n;
                const float before = q == b ? 0 : f->CalcTextSizeA(px, FLT_MAX, 0, b, q).x;
                dl->AddText(f, px, {R(x + before + S(spacing) * static_cast<float>(i)) + off, y + off}, col, q, n);
                q = n;
            }
        }
    }
    void DrawShadowedText(ImDrawList* dl, ImFont* font, float size, ImVec2 pos, ImU32 ink, std::string_view text) {
        if (!dl || text.empty()) return;
        const char* b = text.data();
        const char* e = b + text.size();
        const float o2 = std::max(2.0F, S(kEdge2));
        const float o1 = std::max(1.0F, S(kEdge1));
        const float x = R(pos.x), y = R(pos.y);
        dl->AddText(font, size, {x + o2, y + o2}, P().e2, b, e);
        dl->AddText(font, size, {x + o1, y + o1}, P().e1, b, e);
        dl->AddText(font, size, {x, y}, ink, b, e);
    }
    void ShadowTextItem(std::string_view text, ImU32 ink) {
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopStyleColor();
        DrawShadowedText(ImGui::GetWindowDrawList(), ImGui::GetFont(), ImGui::GetFontSize(), ImGui::GetItemRectMin(), ink, text);
    }

    // FO4 pane brackets: 2 px lines top and bottom, 8 px ticks, a black copy +1.
    void Brackets(ImDrawList* dl, float x0, float y0, float x1, float y1) {
        const float l = S(kBracketLine), t = S(kBracketTick), o = std::max(1.0F, S(1));
        const float pc[6][4] = {{x0, y0, x1, y0 + l}, {x0, y0, x0 + l, y0 + t}, {x1 - l, y0, x1, y0 + t},
                                {x0, y1 - l, x1, y1}, {x0, y1 - t, x0 + l, y1}, {x1 - l, y1 - t, x1, y1}};
        // Expand clip by +o on right/bottom so the black shadow copy is never clipped at a window's own edge.
        dl->PushClipRect({R(x0), R(y0)}, {R(x1) + o + 1.0F, R(y1) + o + 1.0F}, false);
        for (const auto& r : pc) Box(dl, r[0] + o, r[1] + o, r[2] + o, r[3] + o, IM_COL32(0, 0, 0, 255));
        for (const auto& r : pc) Box(dl, r[0], r[1], r[2], r[3], P().accent);
        dl->PopClipRect();
    }
    namespace {
        void Diamond(ImDrawList* dl, float cx, float cy, float r, ImU32 c, float line) {
            dl->AddQuad({cx, cy - r}, {cx + r, cy}, {cx, cy + r}, {cx - r, cy}, c, std::max(1.0F, line));
        }
        void Diamond(ImDrawList* dl, float cx, float cy, float r, ImU32 c) { Diamond(dl, cx, cy, r, c, S(1)); }

        void FramedPane(ImDrawList* dl, const Rc& r, ImU32 glass) {
            const auto& p = P();
            if (FramesItself(p.look)) return FramePane(dl, p.look, r, glass, p.paneLine, p.accent, Cur().s);
            Box(dl, r.x0, r.y0, r.x1, r.y1, glass);
            if (p.brackets)
                Brackets(dl, r.x0, r.y0, r.x1, r.y1);
            else
                Frame1(dl, r.x0, r.y0, r.x1, r.y1, p.paneLine);
        }
    }

    void FramePane(ImDrawList* dl, Look look, const Rc& r, ImU32 glass, ImU32 line, ImU32 ink, float s) {
        const float o = std::max(1.0F, R(s));
        switch (look) {
        case Look::Skyrim: {
            Box(dl, r.x0, r.y0, r.x1, r.y1, glass);
            const float cy = R((r.y0 + r.y1) / 2), d = R(4 * s), in = R(8 * s);
            for (const float inset : {0.0F, R(3 * s)}) {
                Box(dl, r.x0 + in, r.y0 + inset, r.x1 - in, r.y0 + inset + o, line);
                Box(dl, r.x0 + in, r.y1 - inset - o, r.x1 - in, r.y1 - inset, line);
            }
            // inside the edges, so panes side by side do not pair theirs up across the gap
            Diamond(dl, r.x0 + d + o, cy, d, ink, o);
            Diamond(dl, r.x1 - d - o, cy, d, ink, o);
            return;
        }
        case Look::Starfield:
            Box(dl, r.x0, r.y0, r.x1, r.y1, glass);
            Box(dl, r.x0, r.y0, r.x1, r.y0 + o, line);
            Box(dl, r.x0, r.y1 - o, r.x1, r.y1, line);
            Box(dl, r.x1 - o, r.y0, r.x1, r.y1, line);
            Box(dl, r.x0, r.y0, r.x0 + R(3 * s), r.y1, ink);
            return;
        case Look::Classic: {
            // the backing reaches the brackets and fades out past them, so it has no edge of its own (s is per 1080 line)
            core::framebacking::ClassicBacking(dl, {r.x0, r.y0}, {r.x1, r.y1}, glass, 1.5F * s);
            const float l = R(2 * s), cap = R(8 * s);
            for (const float x : {r.x0, r.x1 - l}) Box(dl, x, r.y0, x + l, r.y1, line);
            Box(dl, r.x0, r.y0, r.x0 + cap, r.y0 + o, line);
            Box(dl, r.x0, r.y1 - o, r.x0 + cap, r.y1, line);
            Box(dl, r.x1 - cap, r.y0, r.x1, r.y0 + o, line);
            Box(dl, r.x1 - cap, r.y1 - o, r.x1, r.y1, line);
            return;
        }
        default:
            Box(dl, r.x0, r.y0, r.x1, r.y1, glass);
            Frame1(dl, r.x0, r.y0, r.x1, r.y1, line);
        }
    }

    // The glass follows the client's pane opacity (theme::Backdrop: unchanged at its default, solid at 100%).
    void Pane(ImDrawList* dl, const Rc& r) { FramedPane(dl, r, theme::Backdrop(P().glass)); }
    void SidePane(ImDrawList* dl, const Rc& r) { FramedPane(dl, r, theme::Backdrop(P().sideGlass)); }
    ImU32 CardBg() { return P().cardBg; }
    void PaneWithAlpha(ImDrawList* dl, const Rc& r, float alpha) {
        const ImU32 a = static_cast<ImU32>(std::clamp(alpha, 0.0F, 1.0F) * 255.0F + 0.5F);
        FramedPane(dl, r, (P().glass & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT));
    }
    void Band(ImDrawList* dl, float x0, float y0, float x1, float y1) {
        const auto& p = P();
        if (p.look == Look::Skyrim) {
            // MenuParts Highlight: two fine rules 6 in from the ends, a diamond at each end (kept inside the row's clip)
            const float in = S(6), d = S(3), cy = R((y0 + y1) / 2);
            Box(dl, x0 + in, y0, x1 - in, y0 + S(1), p.edge);
            Box(dl, x0 + in, y1 - S(1), x1 - in, y1, p.edge);
            Diamond(dl, x0 + d + S(1), cy, d, p.accent);
            Diamond(dl, x1 - d - S(1), cy, d, p.accent);
            return;
        }
        if (p.look == Look::Classic) {
            Box(dl, x0, y0, x1, y1, p.band);
            Frame1(dl, x0, y0, x1, y1, p.accent);
            return;
        }
        const float m = R((x0 + x1) / 2);
        dl->AddRectFilledMultiColor({R(x0), R(y0)}, {m, R(y1)}, p.band, p.bandLight, p.bandLight, p.band);
        dl->AddRectFilledMultiColor({m, R(y0)}, {R(x1), R(y1)}, p.bandLight, p.band, p.band, p.bandLight);
    }
    void Head(ImDrawList* dl, float x0, float y0, float x1, float y1) {
        const auto& p = P();
        Box(dl, x0, y0, x1, y1, p.headBar);
        switch (p.look) {
        case Look::Skyrim: {
            const float d = S(3), y = y1 - S(1);
            Box(dl, x0 + d * 2, y, x1 - d * 2, y1, p.edge);
            Diamond(dl, x0 + d + S(1), R(y + S(0.5F)), d, p.accent);
            Diamond(dl, x1 - d - S(1), R(y + S(0.5F)), d, p.accent);
            break;
        }
        case Look::Starfield: Box(dl, x0, y1 - S(1), x1, y1, p.railLine); break;
        case Look::Classic: Box(dl, x0, y1 - S(1), x1, y1, p.edge); break;
        default: break;
        }
    }

    void Caret(ImDrawList* dl, float cx, float cy, bool open, ImU32 c, bool edge) {
        const auto tri = [&](float o, ImU32 col) {
            if (open)
                dl->AddTriangleFilled({cx - S(4) + o, cy - S(2) + o}, {cx + S(4) + o, cy - S(2) + o}, {cx + o, cy + S(3) + o}, col);
            else
                dl->AddTriangleFilled({cx - S(2) + o, cy - S(4) + o}, {cx - S(2) + o, cy + S(4) + o}, {cx + S(3) + o, cy + o}, col);
        };
        if (edge) {
            tri(S(2), P().e2);
            tri(S(1), P().e1);
        }
        tri(0, c);
    }
    void Triangle(ImDrawList* dl, float cx, float cy, bool right, ImU32 c, bool edge) {
        const auto tri = [&](float o, ImU32 col) {
            if (right)
                dl->AddTriangleFilled({cx - S(3) + o, cy - S(5) + o}, {cx - S(3) + o, cy + S(5) + o}, {cx + S(4) + o, cy + o}, col);
            else
                dl->AddTriangleFilled({cx + S(3) + o, cy - S(5) + o}, {cx + S(3) + o, cy + S(5) + o}, {cx - S(4) + o, cy + o}, col);
        };
        if (edge) {
            tri(S(2), P().e2);
            tri(S(1), P().e1);
        }
        tri(0, c);
    }
    void Magnifier(ImDrawList* dl, float cx, float cy, ImU32 c) {
        for (int pass = 0; pass < 3; ++pass) {
            const float o = pass == 0 ? S(2) : pass == 1 ? S(1) : 0.0F;
            const ImU32 col = pass == 0 ? P().e2 : pass == 1 ? P().e1 : c;
            dl->AddCircle({cx - S(2) + o, cy - S(2) + o}, S(5), col, 16, S(2));
            dl->AddLine({cx + S(2) + o, cy + S(2) + o}, {cx + S(7) + o, cy + S(7) + o}, col, S(2.5F));
        }
    }

    void CheckMark(ImDrawList* dl, float x, float cy, bool on, bool grey, bool head) {
        const auto& p = P();
        const float s = S(kCheck), w = s * 2, y0 = cy - s / 2, y1 = cy + s / 2, inset = S(3);
        const ImU32 lit = grey ? p.dim : p.accent;
        Box(dl, x, y0, x + w, y1, on ? lit : p.field);
        Frame1(dl, x, y0, x + w, y1, on ? lit : grey ? p.faint : head ? p.accent : p.edge);
        const float k = s - inset * 2, kx = on ? x + w - inset - k : x + inset;
        Box(dl, kx, y0 + inset, kx + k, y0 + inset + k, on ? p.onAccent : grey ? p.faint : p.dim);
    }

    // The CORE button: CAPS 13 px, 22 tall, 1 px edge; danger = red, primary = accent.
    void ButtonMark(ImDrawList* dl, float x, float cy, float w, std::string_view caps, bool danger, bool hover, bool primary,
                    bool enabled) {
        const auto& p = P();
        const bool fo4 = Fo4();
        const float h = S(kButtonH);
        const ImU32 tone = danger ? p.red : (hover || primary) ? p.accent : p.text;
        const ImU32 ink = !enabled ? p.dim : tone;
        const ImU32 edge = !enabled ? p.faint : tone;
        if (p.look == Look::Skyrim) {
            const float y0 = cy - h / 2, y1 = cy + h / 2, d = S(3);
            if (enabled && (hover || primary)) Box(dl, x, y0, x + w, y1, (tone & ~IM_COL32_A_MASK) | (hover ? 0x30u : 0x18u) << IM_COL32_A_SHIFT);
            const ImU32 rule = !enabled ? p.faint : (hover || primary || danger) ? tone : p.edge;
            Box(dl, x + d, y0, x + w - d, y0 + S(1), rule);
            Box(dl, x + d, y1 - S(1), x + w - d, y1, rule);
            if (primary && enabled) {
                Diamond(dl, x + d, cy, d, rule);
                Diamond(dl, x + w - d, cy, d, rule);
            }
            Words(dl, x + w / 2, cy, kButtonText, caps, ink, false, Al::Centre);
            return;
        }
        Box(dl, x, cy - h / 2, x + w, cy + h / 2, fo4 ? p.field : p.bg);
        if (enabled) Box(dl, x, cy - h / 2, x + w, cy + h / 2, (tone & ~IM_COL32_A_MASK) | (hover ? 0x60u : 0x38u) << IM_COL32_A_SHIFT);
        if (!fo4) {
            Frame1(dl, x + S(2), cy - h / 2 + S(2), x + w + S(2), cy + h / 2 + S(2), p.e2);
            Frame1(dl, x + S(1), cy - h / 2 + S(1), x + w + S(1), cy + h / 2 + S(1), p.e1);
        }
        Frame1(dl, x, cy - h / 2, x + w, cy + h / 2, edge);
        if (primary && enabled && !danger) {
            if (p.look == Look::Classic) {
                Box(dl, x, cy - h / 2, x + w, cy + h / 2, p.band);
                Words(dl, x + w / 2, cy, kButtonText, caps, p.accent, false, Al::Centre);
                return;
            }
            Box(dl, x, cy - h / 2, x + w, cy + h / 2, p.accent);
            Words(dl, x + w / 2, cy, kButtonText, caps, p.onAccent, false, Al::Centre, 0, false);
            return;
        }
        Words(dl, x + w / 2, cy, kButtonText, caps, ink, false, Al::Centre);
    }
    float ButtonWidth(std::string_view label) {
        label = label.substr(0, label.find("##"));
        return ButtonW(TextW(kButtonText, Caps(label), false), Cur().s);
    }

    void SliderMark(ImDrawList* dl, const ImVec2& mn, const ImVec2& mx, float fraction, std::string_view number, bool grey) {
        const auto& p = P();
        const float cy = R((mn.y + mx.y) / 2), x0 = mn.x, x1 = mx.x;
        const float rh = S(kRailH) / 2;
        Box(dl, x0, cy - rh, x1, cy + rh, p.field);
        Frame1(dl, x0, cy - rh, x1, cy + rh, p.railLine);
        const float tw = S(kThumbW), th = S(kThumbH) / 2;
        const float tx = R(x0 + (x1 - x0 - tw) * std::clamp(fraction, 0.0F, 1.0F));
        Box(dl, tx, cy - th, tx + tw, cy + th, grey ? p.dim : (Fo4() ? p.accent : p.text));
        const float nx = x1 + S(kControlGap), nh = S(kNumberH) / 2;
        Box(dl, nx, cy - nh, nx + S(kNumberW), cy + nh, p.numberBg);
        Frame1(dl, nx, cy - nh, nx + S(kNumberW), cy + nh, grey ? p.faint : p.edge);
        Words(dl, nx + S(kNumberTextX), cy, kButtonText, number, grey ? p.dim : p.text, false);
    }
    float RailWidth(float avail) { return std::max(S(40), std::min(S(kRailMaxW), avail - S(kControlGap + kNumberW))); }

    void ResetMark(ImDrawList* dl, float x, float cy, bool live) {
        const auto& p = P();
        const bool fo4 = Fo4();
        const float w = S(kResetW), h = S(kResetH);
        Box(dl, x, cy - h / 2, x + w, cy + h / 2, fo4 ? p.field : WithA(p.bg, live ? 217 : 153));
        Frame1(dl, x, cy - h / 2, x + w, cy + h / 2, live ? p.red : (fo4 ? p.faint : p.dim));
        // The revert arrow is drawn, not a font glyph (Proton has no Segoe UI Symbol). It is a 3/4 ring open at the upper
        // left with its head at the top pointing left, centred in the frame with even margins (FO4 shadow included).
        const float r = S(4.5F), t = S(1.5F), tip = S(3.5F), hh = S(2.75F), sh = fo4 ? S(kEdge2) : 0.0F;
        const float mw = 2 * r + t, mh = hh + 2 * r + t / 2;
        const float cx = x + (w - mw - sh) / 2 + r + t / 2;
        const float ccy = cy - (mh + sh) / 2 + hh + r;
        const auto arrow = [&](float o, ImU32 col) {
            dl->PathArcTo({cx + o, ccy + o}, r, -IM_PI / 2, IM_PI, 16);
            dl->PathStroke(col, ImDrawFlags_None, t);
            const float bx = cx + S(1) + o, ty = ccy - r + o;
            dl->AddTriangleFilled({bx, ty - hh}, {bx, ty + hh}, {bx - tip, ty}, col);
        };
        if (fo4) {
            arrow(S(kEdge2), p.e2);
            arrow(S(kEdge1), p.e1);
        }
        arrow(0, live ? p.red : p.dim);
    }

    bool ButtonItem(const char* label, bool enabled, ImVec2 size, bool danger, bool primary) {
        std::string_view text(label);
        text = text.substr(0, text.find("##"));
        const float w = size.x > 0 ? size.x : ButtonWidth(text);
        const float h = std::max(S(kButtonH), size.y);
        ImGui::BeginDisabled(!enabled);
        const bool pressed = ImGui::InvisibleButton(label, {w, h}, ImGuiButtonFlags_EnableNav);
        const bool hover = ImGui::IsItemHovered();
        ImGui::EndDisabled();
        const ImVec2 mn = ImGui::GetItemRectMin();
        ButtonMark(ImGui::GetWindowDrawList(), mn.x, mn.y + h / 2, w, Caps(text), danger, hover, primary, enabled);
        return pressed && enabled;
    }

    bool SwitchItem(const char* label, bool on, bool enabled) {
        ImGui::BeginDisabled(!enabled);
        const bool pressed = w::Check(label, on, false, !enabled);
        auto& g = *ImGui::GetCurrentContext();
        auto item = g.LastItemData;
        ImGui::EndDisabled();
        const char* end = ImGui::FindRenderedTextEnd(label);
        if (end != label) {
            const std::string_view text(label, static_cast<std::size_t>(end - label));
            ImGui::SameLine(0, S(kDevGap));
            const ImVec2 at = ImGui::GetCursorScreenPos();
            const float h = ImGui::GetFrameHeight();
            ImGui::Dummy({TextW(kTextSize, text, true), h});
            Words(ImGui::GetWindowDrawList(), at.x, at.y + h / 2, kTextSize, text, enabled ? P().text : P().dim, true);
            // The switch stays the last item, over its label too: the caller's tooltip shows on either and on pad focus.
            const auto& words = g.LastItemData;
            item.Rect.Add(words.Rect);
            item.StatusFlags |= words.StatusFlags & ImGuiItemStatusFlags_HoveredRect;
            g.LastItemData = item;
        }
        client::settingshelp::MarkControl(label);
        return pressed && enabled;
    }

    namespace {
        template <class T>
        bool Slider(const char* id, T& value, T min, T max, const char* format, ImGuiSliderFlags flags) {
            const bool typing = ImGui::TempInputIsActive(ImGui::GetID(id));
            const float rail = RailWidth(ImGui::GetContentRegionAvail().x);
            if (!typing && (flags & ImGuiSliderFlags_NoInput) == 0) {
                // Submitted before the slider so the slider stays the row's last item for its edit/deactivate checks.
                const ImVec2 at = ImGui::GetCursorScreenPos();
                ImGui::SetCursorScreenPos({at.x + rail + S(kControlGap), at.y});
                ImGui::PushID(id);
                const bool open = ImGui::InvisibleButton("##number", {S(kNumberW), ImGui::GetFrameHeight()});
                if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);
                ImGui::PopID();
                ImGui::SetCursorScreenPos(at);
                if (open) ImGui::SetKeyboardFocusHere(0);
            }
            ImGui::SetNextItemWidth(rail);
            if (!typing)
                for (const auto col : {ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive, ImGuiCol_SliderGrab,
                                       ImGuiCol_SliderGrabActive, ImGuiCol_Text})
                    ImGui::PushStyleColor(col, 0u);
            bool changed = false;
            if constexpr (std::is_same_v<T, int>)
                changed = ImGui::SliderInt(id, &value, min, max, format, flags);
            else
                changed = ImGui::SliderFloat(id, &value, min, max, format, flags);
            if (!typing) {
                ImGui::PopStyleColor(6);
                const double lo = static_cast<double>(min), hi = static_cast<double>(max), v = static_cast<double>(value);
                double fraction = (v - lo) / std::max(1e-9, hi - lo);
                if (flags & ImGuiSliderFlags_Logarithmic) {
                    const double l = std::max(lo, 1e-3);
                    fraction = std::log(std::max(v, l) / l) / std::log(std::max(hi, l * 1.001) / l);
                }
                char number[32];
                ImFormatString(number, sizeof(number), format, value);
                const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
                const bool grey = (ImGui::GetItemFlags() & ImGuiItemFlags_Disabled) != 0;
                SliderMark(ImGui::GetWindowDrawList(), mn, mx, static_cast<float>(fraction), number, grey);
                if (ImGui::IsItemHovered() || ImGui::IsItemActive()) {
                    char lo[32], hi[32];
                    ImFormatString(lo, sizeof(lo), format, min);
                    ImFormatString(hi, sizeof(hi), format, max);
                    const float cy = R((mn.y + mx.y) / 2) + S(kRangeDy);
                    Words(ImGui::GetWindowDrawList(), mn.x, cy, kRangeText, lo, P().dim, false, Al::Left, 0, false);
                    Words(ImGui::GetWindowDrawList(), mx.x, cy, kRangeText, hi, P().dim, false, Al::Right, 0, false);
                }
            }
            return changed;
        }
    }
    bool SliderFloatItem(const char* id, float& value, float min, float max, const char* format, ImGuiSliderFlags flags) {
        return Slider(id, value, min, max, format, flags);
    }
    bool SliderIntItem(const char* id, int& value, int min, int max, const char* format, ImGuiSliderFlags flags) {
        return Slider(id, value, min, max, format, flags);
    }

    namespace {
        // Rows touch and Box rounds their edges, so each starts on a whole pixel with a whole-pixel height: ImGui
        // truncates a new line's cursor but not the first one after Indent. The focus frame is drawn inside the row
        // because ImGui's own nav cursor sits 4 px outside it, over the neighbours.
        bool NavRowButton(const char* id, float height) {
            ImGui::SetCursorScreenPos(ImTrunc(ImGui::GetCursorScreenPos()));
            ImGui::PushStyleColor(ImGuiCol_NavCursor, 0u);
            const bool pressed = ImGui::InvisibleButton(id, {std::max(S(40), ImGui::GetContentRegionAvail().x), R(S(height))},
                                                        ImGuiButtonFlags_EnableNav);
            ImGui::PopStyleColor();
            return pressed;
        }
        void NavRowFocus(ImU32 ink) {
            if (!ImGui::IsItemFocused() || !GImGui->NavCursorVisible) return;
            const auto mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
            const float o = S(1);
            Frame1(ImGui::GetWindowDrawList(), mn.x, mn.y, mx.x, mx.y, ink);
            Frame1(ImGui::GetWindowDrawList(), mn.x + o, mn.y + o, mx.x - o, mx.y - o, ink);
        }
    }

    // One page in a page list: 30 tall, bold label. When selected, FO4 fills the whole row
    // in the HUD accent with black text, and the other skins fill it with the selection band and inkOnSel, without a shadow.
    bool NavPage(const char* id, std::string_view label, bool selected) {
        const bool pressed = NavRowButton(id, kNavPageH);
        const auto mn = ImGui::GetItemRectMin();
        const auto mx = ImGui::GetItemRectMax();
        auto* dl = ImGui::GetWindowDrawList();
        const auto& p = P();
        if (selected) {
            if (Fo4())
                Box(dl, mn.x, mn.y, mx.x, mx.y, p.accent);
            else
                Band(dl, mn.x, mn.y, mx.x, mx.y);
        } else if (ImGui::IsItemHovered() && Fo4()) {
            Box(dl, mn.x, mn.y, mx.x, mx.y, p.faint);
        }
        const ImU32 ink = !selected ? p.text : p.inkOnSel;
        const auto shown = Shortened(label, mx.x - mn.x - S(kNavTextX), [](std::string_view text) { return TextW(kTextSize, text, true); });
        Words(dl, mn.x + S(kNavTextX), (mn.y + mx.y) / 2, kTextSize, shown, ink, true, Al::Left, 0, !selected);
        NavRowFocus(selected ? p.inkOnSel : p.accent);
        return pressed;
    }

    void BadgeItem(std::string_view text, int tone) {
        const auto& p = P();
        const std::string caps = Caps(text);
        const float w = R(TextW(kBadgeText, caps, true) + S(kBadgePad) * 2), h = S(kBadgeH);
        const float lineH = std::max(h, ImGui::GetFrameHeight());
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy({w, lineH});
        auto* dl = ImGui::GetWindowDrawList();
        const float cy = R(at.y + lineH / 2);
        const ImU32 ink = ToneInk(p, tone);
        Box(dl, at.x, cy - h / 2, at.x + w, cy + h / 2, Fo4() ? p.field : p.bg);
        Frame1(dl, at.x, cy - h / 2, at.x + w, cy + h / 2, ink);
        Words(dl, at.x + w / 2, cy, kBadgeText, caps, ink, true, Al::Centre, 0, Fo4());
    }

    void CalloutItem(std::string_view text, int tone) {
        const auto& p = P();
        const auto* window = ImGui::GetCurrentWindow();
        const auto start = ImGui::GetCursorScreenPos();
        const float width = window->WorkRect.Max.x - start.x, pad = S(kCalloutPad), bar = S(kCalloutBar);
        auto* dl = ImGui::GetWindowDrawList();
        dl->ChannelsSplit(2);
        dl->ChannelsSetCurrent(1);
        ImGui::SetCursorScreenPos({start.x + bar + pad, start.y + pad});
        ImGui::PushTextWrapPos(start.x + width - pad - window->Pos.x + window->Scroll.x);
        ImGui::PushStyleColor(ImGuiCol_Text, p.text);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
        const float bottom = ImGui::GetItemRectMax().y + pad;
        dl->ChannelsSetCurrent(0);
        Box(dl, start.x, start.y, start.x + width, bottom, p.field);
        Frame1(dl, start.x, start.y, start.x + width, bottom, Fo4() ? p.faint : p.paneLine);
        Box(dl, start.x, start.y, start.x + bar, bottom, ToneInk(p, tone));
        dl->ChannelsMerge();
        ImGui::SetCursorScreenPos(start);
        ImGui::Dummy({width, bottom - start.y});
    }

    void TextItem(std::string_view text, ImU32 ink, bool wrap) {
        ImGui::PushStyleColor(ImGuiCol_Text, ink);
        if (wrap) ImGui::PushTextWrapPos(0.0F);
        ImGui::TextUnformatted(text.data(), text.data() + text.size());
        if (wrap) ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }

    namespace {
        constexpr float kCompileAdvanceRegular = 7.413F / 7.892F, kCompileAdvanceBold = 7.484F / 8.038F;

        void CompileFrame(ImDrawList* dl, const Rc& r, float w, ImU32 col) {
            Box(dl, r.x0, r.y0, r.x1, r.y0 + w, col);
            Box(dl, r.x0, r.y1 - w, r.x1, r.y1, col);
            Box(dl, r.x0, r.y0 + w, r.x0 + w, r.y1 - w, col);
            Box(dl, r.x1 - w, r.y0 + w, r.x1, r.y1 - w, col);
        }
        void CompileBrackets(ImDrawList* dl, const Rc& p, float u, ImU32 ink) {
            const float l = Sz(2.0F * u), t = R(8.0F * u), o = Sz(1.0F * u);
            const Rc pieces[6] = {{p.x0, p.y0, p.x1, p.y0 + l}, {p.x0, p.y0, p.x0 + l, p.y0 + t},
                                  {p.x1 - l, p.y0, p.x1, p.y0 + t}, {p.x0, p.y1 - l, p.x1, p.y1},
                                  {p.x0, p.y1 - t, p.x0 + l, p.y1}, {p.x1 - l, p.y1 - t, p.x1, p.y1}};
            for (const Rc& r : pieces) Box(dl, r.x0 + o, r.y0 + o, r.x1 + o, r.y1 + o, IM_COL32(0, 0, 0, 255));
            for (const Rc& r : pieces) Box(dl, r.x0, r.y0, r.x1, r.y1, ink);
        }
        void CompileWords(ImDrawList* dl, ImFont* regularFont, ImFont* boldFont, bool bold, float em, float u, float cx, float cy,
                          std::string_view text, ImU32 ink, ImU32 e1, ImU32 e2, float spacing) {
            const auto& tf = theme::CurrentFonts();
            ImFont* reg = regularFont ? regularFont : tf.body;
            ImFont* bld = boldFont ? boldFont : tf.bold;
            ImFont* font = bold && bld ? bld : reg ? reg : ImGui::GetFont();
            const float px = R(em * kEm * u);
            const float adv = bold ? kCompileAdvanceBold : kCompileAdvanceRegular;
            const float sp = spacing * u;
            int glyphs = 0;
            for (const char ch : text) {
                if ((static_cast<unsigned char>(ch) & 0xC0) != 0x80) ++glyphs;
            }
            const char* b = text.data();
            const char* e = b + text.size();
            const float width = font->CalcTextSizeA(px, FLT_MAX, 0.0F, b, e).x * adv + sp * static_cast<float>(std::max(0, glyphs - 1));
            const ImFontGlyph* h = font->GetFontBaked(px)->FindGlyph('H');
            const float x = R(cx - width / 2.0F), y = R(cy - (h->Y0 + h->Y1) / 2.0F);
            const float o1 = std::max(1.0F, R(1.0F * u)), o2 = std::max(2.0F, R(2.0F * u));
            for (int pass = 0; pass < 3; ++pass) {
                const float off = pass == 0 ? o2 : pass == 1 ? o1 : 0.0F;
                const ImU32 col = pass == 0 ? e2 : pass == 1 ? e1 : ink;
                int i = 0;
                for (const char* p = b; p < e; ++i) {
                    const char* n = p + 1;
                    while (n < e && (static_cast<unsigned char>(*n) & 0xC0) == 0x80) ++n;
                    const float before = p == b ? 0.0F : font->CalcTextSizeA(px, FLT_MAX, 0.0F, b, p).x;
                    dl->AddText(font, px, {R(x + before * adv + sp * static_cast<float>(i)) + off, y + off}, col, p, n);
                    p = n;
                }
            }
        }
    }

    void DrawCompilePane(ImDrawList* dl, int skin, ImU32 hud, const Rc& pane, const Rc& band, const Rc& bar, const Rc& fill,
                         float centerX, float titleY, float statusY, float u, float line, float titleEm, float statusEm,
                         std::string_view title, std::string_view status, ImFont* regularFont, ImFont* boldFont) {
        const CompilePaneLook look = CompilePaneFor(skin, hud);
        Box(dl, pane.x0, pane.y0, pane.x1, pane.y1, look.pane);
        if (look.band) Box(dl, band.x0, band.y0, band.x1, band.y1, look.band);
        if (look.brackets)
            CompileBrackets(dl, pane, u, hud);
        else
            CompileFrame(dl, pane, line, kCompilePaneBorder);
        CompileWords(dl, regularFont, boldFont, true, titleEm, u, centerX, titleY, title, look.title, look.edge1, look.edge2,
                     look.titleSpacing);
        Box(dl, bar.x0, bar.y0, bar.x1, bar.y1, look.track);
        CompileFrame(dl, bar, line, look.trackLine);
        if (fill.x1 > fill.x0) {
            if (look.brackets) {
                Box(dl, fill.x0, fill.y0, fill.x1, fill.y1, look.fill);
            } else {
                Box(dl, fill.x0, fill.y0, fill.x1, fill.y1, look.rimOuter);
                Box(dl, fill.x0 + line, fill.y0 + line, fill.x1 - line, fill.y1 - line, look.rimInner);
                Box(dl, fill.x0 + 2.0F * line, fill.y0 + 2.0F * line, fill.x1 - 2.0F * line, fill.y1 - 2.0F * line, look.fill);
            }
        }
        CompileWords(dl, regularFont, boldFont, false, statusEm, u, centerX, statusY, status, look.text, look.edge1, look.edge2, 0.0F);
    }

    void IconMark(ImDrawList* dl, const ImVec2& mn, const ImVec2& mx, bool active, bool hover, bool enabled) {
        const auto& p = P();
        const float s = S(kIconBox), cx = R((mn.x + mx.x) / 2), cy = R((mn.y + mx.y) / 2);
        const float x0 = cx - s / 2, y0 = cy - s / 2;
        Box(dl, x0, y0, x0 + s, y0 + s, Fo4() ? p.field : p.bg);
        Frame1(dl, x0, y0, x0 + s, y0 + s, !enabled ? p.faint : (active || hover) ? p.accent : p.edge);
    }
}

namespace fusionui::modern::w {
    bool Check(const char* id, bool on, bool head, bool grey) {
        using namespace skin;
        const float s = S(kCheck);
        const float h = std::max(s, ImGui::GetFrameHeight());
        const bool pressed = ImGui::InvisibleButton(id, {s * 2, h}, ImGuiButtonFlags_EnableNav);
        const ImVec2 mn = ImGui::GetItemRectMin();
        CheckMark(ImGui::GetWindowDrawList(), mn.x, (mn.y + ImGui::GetItemRectMax().y) / 2, on, grey, head);
        return pressed;
    }

    bool LabelledCheck(const char* label, const char* id, bool on) {
        using namespace skin;
        const float h = ImGui::GetFrameHeight();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        ImGui::Dummy({TextW(kTextSize, label, true), h});
        Words(ImGui::GetWindowDrawList(), at.x, at.y + h / 2, kTextSize, label, P().text, true);
        ImGui::SameLine(0, S(kDevGap));
        return Check(id, on);
    }

    int Choice(const char* id, std::string_view value, float width, bool grey, bool canBack, bool canForward) {
        using namespace skin;
        const auto& p = P();
        const ImU32 ink = grey ? p.dim : p.text;
        const float h = ImGui::GetFrameHeight(), aw = S(16);
        ImGui::PushID(id);
        int step = -1;
        const ImVec2 at = ImGui::GetCursorScreenPos();
        if (canBack) {
            if (ImGui::InvisibleButton("##back", {aw, h}, ImGuiButtonFlags_EnableNav)) step = 0;
        } else {
            ImGui::Dummy({aw, h});
        }
        ImGui::SameLine(0, 0);
        ImGui::Dummy({std::max(0.0F, width - aw * 2), h});
        ImGui::SameLine(0, 0);
        if (canForward) {
            if (ImGui::InvisibleButton("##forward", {aw, h}, ImGuiButtonFlags_EnableNav)) step = 1;
        } else {
            ImGui::Dummy({aw, h});
        }
        ImGui::PopID();
        auto* dl = ImGui::GetWindowDrawList();
        const float cy = at.y + h / 2;
        if (canBack) Triangle(dl, at.x + S(kChoiceArrowX), cy, false, ink, true);
        if (canForward) Triangle(dl, at.x + width - S(kChoiceArrowX), cy, true, ink, true);
        Words(dl, at.x + width / 2, cy, kTextSize, Caps(value), ink, true, Al::Centre);
        return step;
    }

    bool ResetButton(const char* id, bool live) {
        using namespace skin;
        const float h = std::max(S(kResetH), ImGui::GetFrameHeight());
        const bool pressed = ImGui::InvisibleButton(id, {S(kResetW), h}, ImGuiButtonFlags_EnableNav);
        const ImVec2 mn = ImGui::GetItemRectMin();
        ResetMark(ImGui::GetWindowDrawList(), mn.x, (mn.y + ImGui::GetItemRectMax().y) / 2, live);
        return pressed;
    }

    namespace {
        void NavGroupMark(std::string_view name, bool open) {
            using namespace skin;
            const auto mn = ImGui::GetItemRectMin();
            const auto mx = ImGui::GetItemRectMax();
            auto* dl = ImGui::GetWindowDrawList();
            const float cy = (mn.y + mx.y) / 2;
            Head(dl, mn.x, mn.y + S(1), mx.x, mx.y - S(1));
            Caret(dl, mn.x + S(kNavCaretX), cy, open, P().accent);
            Words(dl, mn.x + S(kNavTextX), cy, kTextSize, Caps(name), Fo4() ? P().text : P().accent, true, Al::Left, kNavGroupSpacing);
        }
    }

    void NavGroup(std::string_view name) {
        using namespace skin;
        ImGui::Dummy({std::max(S(40), ImGui::GetContentRegionAvail().x), R(S(kNavGroupH))});
        NavGroupMark(name, true);
    }

    bool NavGroup(const char* id, std::string_view name, bool open) {
        using namespace skin;
        const bool pressed = NavRowButton(id, kNavGroupH);
        if (pressed) open = !open;
        NavGroupMark(name, open);
        NavRowFocus(P().accent);
        return open;
    }

    bool FoldCaret(const char* id, bool open) {
        using namespace skin;
        const float s = S(kCheck), h = std::max(s, ImGui::GetFrameHeight());
        const bool pressed = ImGui::InvisibleButton(id, {s, h}, ImGuiButtonFlags_EnableNav);
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        Caret(ImGui::GetWindowDrawList(), R((mn.x + mx.x) / 2), R((mn.y + mx.y) / 2), open,
              ImGui::IsItemHovered() ? P().text : P().accent);
        return pressed;
    }

    bool SubFold(const char* id, std::string_view title) {
        using namespace skin;
        const float x0 = ImGui::GetCursorScreenPos().x;
        const auto places = skin::SubFold(x0, S(1));
        // the stock arrow and label are hidden (text ink 0, label after ###); the frame padding gives the head its height
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {0, std::max(0.0F, (places.height - ImGui::GetFontSize()) / 2)});
        ImGui::PushStyleColor(ImGuiCol_Text, 0u);
        const bool open = ImGui::TreeNodeEx(id, ImGuiTreeNodeFlags_SpanAvailWidth | ImGuiTreeNodeFlags_FramePadding);
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
        const ImVec2 mn = ImGui::GetItemRectMin(), mx = ImGui::GetItemRectMax();
        const float cy = R((mn.y + mx.y) / 2);
        auto* dl = ImGui::GetWindowDrawList();
        Caret(dl, places.caretX, cy, open, P().accent);
        Words(dl, places.textX, cy, kTextSize, title, P().text, true);
        return open;
    }

    float KeyHintWidth(std::string_view key, std::string_view label) {
        using namespace skin;
        return KeyCapW(TextW(kTextSize, key, true), S(1)) + S(kKeyLabelGap) + TextW(kHintText, Caps(label), true);
    }

    float KeyHint(ImDrawList* dl, float x, float cy, std::string_view key, std::string_view label) {
        using namespace skin;
        const auto& p = P();
        const bool fo4 = Fo4();
        const std::string shown = Caps(label);
        label = shown;
        const float kw = KeyCapW(TextW(kTextSize, key, true), S(1)), kh = S(kKeyH), y0 = cy - kh / 2, y1 = cy + kh / 2;
        Box(dl, x, y0, x + kw, y1, p.keyGlass);
        switch (p.look) {
        case Look::Skyrim:  // the key between two fine uprights
            Box(dl, x, y0, x + S(1), y1, p.keyLine);
            Box(dl, x + kw - S(1), y0, x + kw, y1, p.keyLine);
            break;
        case Look::Starfield: dl->AddRect({x, y0}, {x + kw, y1}, p.keyLine, S(4), 0, std::max(1.0F, S(1))); break;
        case Look::Classic: Frame1(dl, x, y0, x + kw, y1, p.keyLine); break;
        default: break;
        }
        if (FramesItself(p.look)) {
            Words(dl, x + kw / 2, cy, kTextSize, key, p.text, true, Al::Centre);
            Words(dl, x + kw + S(kKeyLabelGap), cy, kHintText, label, p.text, true);
            return kw + S(kKeyLabelGap) + TextW(kHintText, label, true);
        }
        const float l = S(2), t = S(kKeyTick);
        for (int pass = 0; pass < 3; ++pass) {
            const float o = pass == 0 ? S(2) : pass == 1 ? S(1) : 0.0F;
            const ImU32 c = pass == 0 ? p.e2 : pass == 1 ? p.e1 : p.keyLine;
            if (fo4) {
                for (int side = 0; side < 2; ++side) {
                    const float bx = (side == 0 ? x : x + kw - l) + o, tx0 = (side == 0 ? x : x + kw - t) + o;
                    Box(dl, bx, y0 + o, bx + l, y1 + o, c);
                    Box(dl, tx0, y0 + o, tx0 + t, y0 + l + o, c);
                    Box(dl, tx0, y1 - l + o, tx0 + t, y1 + o, c);
                }
            } else {
                Box(dl, x + o, y0 + o, x + kw + o, y0 + l + o, c);
                Box(dl, x + o, y1 - l + o, x + kw + o, y1 + o, c);
                Box(dl, x + o, y0 + o, x + l + o, y1 + o, c);
                Box(dl, x + kw - l + o, y0 + o, x + kw + o, y1 + o, c);
            }
        }
        Words(dl, x + kw / 2, cy, kTextSize, key, fo4 ? p.accent : p.text, true, Al::Centre);
        Words(dl, x + kw + S(kKeyLabelGap), cy, kHintText, label, fo4 ? p.accent : p.text, true);
        return kw + S(kKeyLabelGap) + TextW(kHintText, label, true);
    }
}
