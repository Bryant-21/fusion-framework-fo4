#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

// The two menu skins (0 = FO4 skin, 1 = second skin), approved 2026-11-21. A client opts in per frame with
// w::skin::Begin (SkinWidgets.h); the widgets then draw this look.
// Pure numbers, engine-free so a host check can pin them. Sizes are px at 1080 (callers scale with theme::Px) and are
// the same in both skins; only colours differ. Colours are packed like IM_COL32 (a << 24 | b << 16 | g << 8 | r).
// FO4-skin tones follow the player's HUD colour: each is its reference value at the vanilla HUD (18, 255, 21) scaled
// per channel by hud / vanilla, so the vanilla HUD gives the reference exactly and any other HUD keeps the hue.
namespace fusionui::modern::skin
{
	using Col = std::uint32_t;

	[[nodiscard]] constexpr Col Rgba(int a_r, int a_g, int a_b, float a_a = 1.0F) noexcept
	{
		const auto c = [](int a_v) { return static_cast<Col>(a_v < 0 ? 0 : (a_v > 255 ? 255 : a_v)); };
		const int a = static_cast<int>(a_a * 255.0F + 0.5F);
		return c(a) << 24 | c(a_b) << 16 | c(a_g) << 8 | c(a_r);
	}
	[[nodiscard]] constexpr int ChR(Col a_c) noexcept { return static_cast<int>(a_c & 0xFF); }
	[[nodiscard]] constexpr int ChG(Col a_c) noexcept { return static_cast<int>(a_c >> 8 & 0xFF); }
	[[nodiscard]] constexpr int ChB(Col a_c) noexcept { return static_cast<int>(a_c >> 16 & 0xFF); }
	[[nodiscard]] constexpr int ChA(Col a_c) noexcept { return static_cast<int>(a_c >> 24 & 0xFF); }

	[[nodiscard]] inline int SanitizeSkin(int a_value) noexcept { return a_value == 1 ? 1 : 0; }

	inline constexpr int kVanillaHud[3] = { 18, 255, 21 };

	// A tone given at the vanilla HUD, moved to the player's HUD channel by channel.
	[[nodiscard]] inline Col Hud(Col a_hud, int a_r, int a_g, int a_b, float a_a = 1.0F) noexcept
	{
		const auto ch = [](int a_hudC, int a_ref, int a_van) {
			return static_cast<int>(std::floor(static_cast<float>(a_hudC) * static_cast<float>(a_ref) / static_cast<float>(a_van) + 0.5F));
		};
		return Rgba(ch(ChR(a_hud), a_r, kVanillaHud[0]), ch(ChG(a_hud), a_g, kVanillaHud[1]), ch(ChB(a_hud), a_b, kVanillaHud[2]), a_a);
	}

	// Which game's menus the skin draws. Fo4 / Fo76 are skins 0 / 1; Skyrim, Starfield and Classic (Fallout 3 / New Vegas)
	// draw the skin's layout in Fusion HUD's look for that game (styles/Frames.h Panel, MenuParts Highlight); Themed is
	// skin 1's layout in a theme's colours (FromTheme).
	enum class Look
	{
		Fo4,
		Fo76,
		Skyrim,
		Starfield,
		Classic,
		Themed
	};

	// Skyrim sets its menus in mixed case; the others keep the skin's capitals (Starfield's captions, FO3/FNV's tabs).
	[[nodiscard]] constexpr bool Capitals(Look a_look) noexcept { return a_look != Look::Skyrim; }
	// The looks whose panes (and tool windows) draw Fusion HUD's panel frame instead of a plain border.
	[[nodiscard]] constexpr bool FramesItself(Look a_look) noexcept
	{
		return a_look == Look::Skyrim || a_look == Look::Starfield || a_look == Look::Classic;
	}

	struct Palette
	{
		Col glass, sideGlass, cardBg, text, accent, dim, faint, edge, sel, field, line, rowLine, stripe, red, e1, e2, bg;
		Col headBar, paneLine, rowSep, railLine, numberBg;
		Col scrollFill, scrollEdge, scrollThumb, scrollLine, keyGlass, keyLine;
		Col band, bandLight, inkOnSel;  // the selection band (edges, centre) and the text on it
		bool brackets;
		Look look;
		Col onAccent;  // text on a solid accent fill (a primary button, a switched-on knob)
	};
	inline constexpr Col kInkOnSel = Rgba(0x18, 0x1c, 0x1d);
	inline constexpr Col kBandGold = Rgba(0xf5, 0xcb, 0x5b), kBandLight = Rgba(0xf9, 0xe1, 0x8c);

	[[nodiscard]] inline Palette For(int a_skin, Col a_hud) noexcept
	{
		Palette p{};
		if (SanitizeSkin(a_skin) == 0) {
			const auto k = [&](float a_k, float a_a = 1.0F) {
				return Hud(a_hud, static_cast<int>(18 * a_k + 0.5F), static_cast<int>(255 * a_k + 0.5F), static_cast<int>(21 * a_k + 0.5F), a_a);
			};
			p.glass = k(30.0F / 255.0F, 0.86F);
			p.sideGlass = p.glass;
			p.cardBg = 0;
			p.text = k(1.0F);
			p.accent = k(1.0F);
			p.dim = k(0.72F);
			p.faint = k(77.0F / 255.0F);
			p.edge = Hud(a_hud, 0x0c, 0x9d, 0x10);
			p.sel = Hud(a_hud, 0x09, 0x5c, 0x0e);
			p.field = k(14.0F / 255.0F, 0.6F);
			p.line = Hud(a_hud, 16, 230, 19, 0.25F);
			p.rowLine = Hud(a_hud, 16, 230, 19, 0.07F);
			p.stripe = Hud(a_hud, 16, 230, 19, 0.035F);
			p.red = Rgba(0xee, 0x56, 0x37);
			p.e1 = k(23.0F / 255.0F);
			p.e2 = k(3.0F / 255.0F);
			p.bg = Hud(a_hud, 0x06, 0x11, 0x09);
			p.headBar = Hud(a_hud, 16, 230, 19, 0.22F);
			p.paneLine = 0;
			p.rowSep = 0;
			p.railLine = k(0.2F);
			p.numberBg = p.bg;
			p.scrollFill = Hud(a_hud, 0, 17, 0);
			p.scrollEdge = Hud(a_hud, 4, 51, 4);
			p.scrollThumb = p.accent;
			p.scrollLine = Hud(a_hud, 1, 14, 1);
			p.keyGlass = p.glass;
			p.keyLine = p.accent;
			p.band = p.accent;
			p.bandLight = p.accent;
			p.inkOnSel = Rgba(0, 0, 0);
			p.brackets = true;
			p.look = Look::Fo4;
			p.onAccent = p.inkOnSel;
			return p;
		}
		p.glass = Rgba(24, 28, 29, 0.88F);
		p.sideGlass = Rgba(15, 18, 19, 0.92F);
		p.cardBg = Rgba(220, 236, 238, 0.055F);
		p.text = Rgba(0xff, 0xff, 0xcb);
		p.accent = Rgba(0xf5, 0xcb, 0x5b);
		p.dim = Rgba(0x9a, 0xa4, 0xa9);
		p.faint = Rgba(255, 255, 203, 0.25F);
		p.edge = Rgba(255, 255, 203, 0.6F);
		p.sel = 0;
		p.field = Rgba(12, 15, 16, 0.78F);
		p.line = 0;
		p.rowLine = 0;
		p.stripe = 0;
		p.red = Rgba(0xf6, 0x72, 0x59);
		p.e1 = Rgba(0, 0, 0);
		p.e2 = Rgba(0, 0, 0, 0.6F);
		p.bg = Rgba(0x18, 0x1c, 0x1d);
		p.headBar = Rgba(4, 6, 7, 0.75F);
		p.paneLine = Rgba(0x18, 0x1c, 0x1d);
		p.rowSep = Rgba(0, 0, 0, 0.45F);
		p.railLine = Rgba(0xff, 0xff, 0xcb, 0.2F);
		p.numberBg = p.field;
		p.scrollFill = Rgba(19, 23, 23);
		p.scrollEdge = Rgba(49, 41, 18);
		p.scrollThumb = Rgba(245, 203, 91);
		p.scrollLine = Rgba(17, 20, 20);
		p.keyGlass = Rgba(29, 24, 11, 0.62F);
		p.keyLine = Rgba(245, 203, 91);
		p.band = kBandGold;
		p.bandLight = kBandLight;
		p.inkOnSel = kInkOnSel;
		p.brackets = false;
		p.look = Look::Fo76;
		p.onAccent = kInkOnSel;
		return p;
	}

	// Any other theme family: the second skin's layout in that family's own colours (theme.h's palette after Apply).
	struct ThemeColors
	{
		Col background, input, text, accent, onAccent, faint, error;
	};
	[[nodiscard]] constexpr Col WithA(Col a_c, int a_a) noexcept { return (a_c & 0x00FFFFFFu) | static_cast<Col>(a_a < 0 ? 0 : (a_a > 255 ? 255 : a_a)) << 24; }
	[[nodiscard]] constexpr Col Mix(Col a_a, Col a_b, float a_t) noexcept
	{
		const auto ch = [&](int a_shift) {
			const float x = static_cast<float>(a_a >> a_shift & 0xFF), y = static_cast<float>(a_b >> a_shift & 0xFF);
			return static_cast<Col>(static_cast<int>(x + (y - x) * a_t + 0.5F)) << a_shift;
		};
		return ch(0) | ch(8) | ch(16) | ch(24);
	}
	[[nodiscard]] inline Palette FromTheme(const ThemeColors& a_t) noexcept
	{
		constexpr Col black = Rgba(0, 0, 0), white = Rgba(255, 255, 255);
		const Col solid = WithA(a_t.background, 255);
		const int glassA = std::max(ChA(a_t.background), 0xDC);
		Palette p{};
		p.glass = WithA(a_t.background, glassA);
		p.sideGlass = WithA(Mix(solid, black, 0.25F), glassA);
		p.cardBg = WithA(a_t.text, 14);
		p.text = a_t.text;
		p.accent = a_t.accent;
		p.dim = Mix(a_t.faint, a_t.text, 0.35F);
		p.faint = WithA(a_t.text, 64);
		p.edge = WithA(a_t.text, 153);
		p.sel = 0;
		p.field = WithA(Mix(solid, black, 0.4F), 200);
		p.line = 0;
		p.rowLine = 0;
		p.stripe = 0;
		p.red = a_t.error;
		p.e1 = black;
		p.e2 = WithA(black, 153);
		p.bg = Mix(solid, black, 0.2F);
		p.headBar = WithA(Mix(WithA(a_t.input, 255), black, 0.5F), 191);
		p.paneLine = p.bg;
		p.rowSep = WithA(black, 115);
		p.railLine = WithA(a_t.text, 51);
		p.numberBg = p.field;
		p.scrollFill = Mix(solid, black, 0.3F);
		p.scrollEdge = Mix(solid, WithA(a_t.accent, 255), 0.2F);
		p.scrollThumb = a_t.accent;
		p.scrollLine = Mix(solid, black, 0.4F);
		p.keyGlass = WithA(Mix(solid, WithA(a_t.accent, 255), 0.1F), 158);
		p.keyLine = a_t.accent;
		p.band = a_t.accent;
		p.bandLight = Mix(a_t.accent, white, 0.35F);
		p.inkOnSel = a_t.onAccent;
		p.brackets = false;
		p.look = Look::Themed;
		p.onAccent = a_t.onAccent;
		return p;
	}

	// Skyrim, Starfield and Classic in Fusion HUD's inks: the player's HUD colour on the game's own glass (styles/Frames.h
	// Panel: Skyrim black at 190, Starfield navy 16 27 39 at 225, FO3 / FNV neutral 13 13 13 at 170). Skyrim and Classic
	// mark a selection without filling it, so their band ink is the text; Starfield fills it solid.
	[[nodiscard]] inline Palette ForLook(Look a_look, Col a_hud) noexcept
	{
		if (a_look == Look::Fo4 || a_look == Look::Fo76) return For(a_look == Look::Fo4 ? 0 : 1, a_hud);
		constexpr Col black = Rgba(0, 0, 0);
		const Col hud = WithA(a_hud, 255);
		const auto shade = [&](float a_k, int a_a = 255) { return WithA(Mix(black, hud, a_k), a_a); };
		Palette p{};
		p.text = hud;
		p.accent = hud;
		p.red = Rgba(0xf0, 0x6e, 0x5a);
		p.sel = 0;
		p.line = 0;
		p.rowLine = 0;
		p.stripe = 0;
		p.cardBg = 0;
		p.scrollThumb = hud;
		p.keyLine = hud;
		p.brackets = false;
		p.look = a_look;
		switch (a_look) {
		case Look::Skyrim:
			p.glass = Rgba(0, 0, 0, 0.745F);
			p.sideGlass = Rgba(0, 0, 0, 0.8F);
			p.dim = shade(0.62F);
			p.faint = WithA(hud, 64);
			p.edge = WithA(hud, 153);
			p.field = Rgba(0, 0, 0, 0.45F);
			p.e1 = Rgba(0, 0, 0, 0.75F);
			p.e2 = 0;
			p.bg = Rgba(10, 10, 10);
			p.headBar = 0;
			p.paneLine = WithA(hud, 153);
			p.rowSep = WithA(hud, 38);
			p.railLine = WithA(hud, 153);
			p.scrollFill = Rgba(0, 0, 0, 0.5F);
			p.scrollEdge = WithA(hud, 90);
			p.scrollLine = black;
			p.keyGlass = 0;
			p.band = 0;
			p.bandLight = 0;
			p.inkOnSel = hud;
			p.onAccent = Rgba(10, 10, 10);
			break;
		case Look::Starfield:
			p.glass = Rgba(16, 27, 39, 0.882F);
			p.sideGlass = Rgba(0x0c, 0x18, 0x21, 0.92F);
			p.cardBg = Rgba(0x3a, 0x43, 0x48, 0.35F);  // the game's unselected list row, held back so the navy shows
			p.dim = shade(0.66F);
			p.faint = WithA(hud, 64);
			p.edge = WithA(hud, 166);
			p.field = Rgba(0x0c, 0x18, 0x21, 0.85F);
			p.e1 = 0;
			p.e2 = 0;
			p.bg = Rgba(0x0c, 0x18, 0x21);
			p.headBar = Rgba(0x12, 0x19, 0x23, 0.96F);
			p.paneLine = WithA(hud, 166);
			p.rowSep = Rgba(0x5e, 0x66, 0x71, 0.5F);
			p.railLine = Rgba(0x5e, 0x66, 0x71);
			p.scrollFill = Rgba(0x0c, 0x18, 0x21);
			p.scrollEdge = Rgba(0x5e, 0x66, 0x71);
			p.scrollLine = Rgba(0x0c, 0x18, 0x21);
			p.keyGlass = Rgba(0x0c, 0x18, 0x21, 0.8F);
			p.band = hud;
			p.bandLight = hud;
			p.inkOnSel = Rgba(0, 0, 0);
			p.onAccent = p.inkOnSel;
			break;
		default:  // Classic: Pip-Boy 3000 phosphor in the HUD colour
			p.glass = Rgba(13, 13, 13, 0.667F);
			p.sideGlass = p.glass;
			p.dim = shade(0.55F);
			p.faint = WithA(hud, 70);
			p.edge = hud;
			p.sel = WithA(hud, 40);
			p.field = WithA(shade(0.12F), 160);
			p.e1 = Rgba(0, 0, 0, 0.6F);
			p.e2 = 0;
			p.bg = Rgba(13, 13, 13);
			p.headBar = WithA(hud, 28);
			p.paneLine = hud;
			p.rowSep = WithA(hud, 38);
			p.railLine = WithA(hud, 120);
			p.scrollFill = Rgba(13, 13, 13);
			p.scrollEdge = WithA(hud, 90);
			p.scrollLine = black;
			p.keyGlass = 0;
			p.band = WithA(hud, 40);
			p.bandLight = p.band;
			p.inkOnSel = hud;
			p.onAccent = Rgba(13, 13, 13);
			break;
		}
		p.numberBg = p.field;
		return p;
	}

	// How far a Classic pane's soft black backing fades to clear inside its brackets (styles/Frames.h kClassicFeather: the
	// visible part of solid_black.dds's alpha ramp).
	inline constexpr float kClassicFeather = 16.0F;

	// ---- sizes (px at 1080, both skins)
	inline constexpr float kWindowW = 1680.0F, kWindowH = 1000.0F;
	inline constexpr float kTopBarH = 58.0F, kStatusH = 34.0F, kPaneGap = 8.0F, kSideW = 240.0F;
	inline constexpr float kBracketLine = 2.0F, kBracketTick = 8.0F;
	inline constexpr float kEdge1 = 1.0F, kEdge2 = 2.0F;  // text / mark edge copies, bottom-right
	inline constexpr float kTitleSize = 22.0F, kTitleSpacing = 0.5F, kNavGroupSpacing = 0.3F;
	inline constexpr float kTextSize = 14.0F, kButtonText = 13.0F, kHintText = 16.0F;
	inline constexpr float kButtonH = 22.0F, kButtonPad = 16.0F, kButtonGap = 8.0F, kBarRight = 18.0F;
	inline constexpr float kCheck = 14.0F, kDevGap = 8.0F;
	inline constexpr float kSearchH = 24.0F, kSearchLeft = 14.0F, kSearchToDev = 24.0F, kMagnifierX = 14.0F;
	inline constexpr float kHeadInset = 8.0F, kHeadH = 28.0F, kHeadTextX = 12.0F;
	inline constexpr float kNavPageH = 30.0F, kNavGroupH = 29.0F, kNavTextX = 24.0F, kNavCaretX = 12.0F, kNavSelBar = 3.0F;
	inline constexpr float kRowH = 27.0F, kPresetH = 25.0F, kLabelX = 12.0F, kLabelW = 230.0F, kControlGap = 10.0F;
	inline constexpr float kSubIndent = 14.0F, kCaretToText = 16.0F;
	inline constexpr float kRailH = 4.0F, kThumbW = 11.0F, kThumbH = 15.0F, kRailMaxW = 230.0F;
	inline constexpr float kNumberW = 84.0F, kNumberH = 20.0F, kNumberTextX = 6.0F;
	inline constexpr float kChoiceW = 150.0F, kChoiceArrowX = 6.0F;
	inline constexpr float kResetW = 22.0F, kResetH = 20.0F, kResetGlyph = 17.0F, kResetRight = 12.0F;
	inline constexpr float kColumnGap = 16.0F, kScrollW = 13.0F, kScrollTrack0 = 3.0F, kScrollTrack1 = 9.0F;
	inline constexpr float kKeyH = 21.0F, kKeyMinW = 21.0F, kKeyPad = 9.6F, kKeyLabelGap = 4.0F, kKeyTick = 4.0F;
	// CORE hint bar standard: the key cap row sits kHintBarGap under the body; fps text kBarRight in from the right.
	inline constexpr float kHintBarGap = 8.0F, kFpsText = 14.0F;
	// FUSIONUI4: badges (CAPS in a 1 px frame), callouts (field box + tone bar), icon boxes, slider range words.
	inline constexpr float kBadgeH = 18.0F, kBadgePad = 6.0F, kBadgeText = 12.0F, kBadgeGap = 6.0F;
	inline constexpr float kCalloutPad = 10.0F, kCalloutBar = 3.0F;
	inline constexpr float kIconBox = 22.0F, kRangeText = 10.0F, kRangeDy = 9.0F;
	inline constexpr float kFoldCaretX = 4.0F;  // fold caret centre from the head's text x (concept DrawFold)

	// The ink of a badge / callout tone (0 neutral, 1 accent, 2 ok, 3 warn, 4 error). Warn and error are the skin's red,
	// so "Restart pending" reads in CORE FO4 ee5637 / second-skin f67259.
	[[nodiscard]] inline Col ToneInk(const Palette& a_p, int a_tone) noexcept
	{
		switch (a_tone) {
		case 1: return a_p.accent;
		case 2: return a_p.text;
		case 3:
		case 4: return a_p.red;
		default: return a_p.dim;
		}
	}

	[[nodiscard]] inline float R(float a_v) noexcept { return std::floor(a_v + 0.5F); }

	struct Rc
	{
		float x0, y0, x1, y1;
	};

	// The four panes and the hint bar of the window (x, y, w, h = the window rect), at scale s.
	struct Panes
	{
		Rc title, bar, list, page;
		float hintY0, hintY1;
	};
	[[nodiscard]] inline Panes LayOut(float a_x, float a_y, float a_w, float a_h, float a_s) noexcept
	{
		const float gap = kPaneGap * a_s, sideX1 = a_x + kSideW * a_s, barY1 = a_y + kTopBarH * a_s;
		const float bodyY0 = barY1 + gap, bodyY1 = a_y + a_h - kStatusH * a_s;
		Panes p{};
		p.title = { R(a_x), R(a_y), R(sideX1), R(barY1) };
		p.bar = { R(sideX1 + gap), R(a_y), R(a_x + a_w), R(barY1) };
		p.list = { R(a_x), R(bodyY0), R(sideX1), R(bodyY1) };
		p.page = { R(sideX1 + gap), R(bodyY0), R(a_x + a_w), R(bodyY1) };
		p.hintY0 = R(bodyY1);
		p.hintY1 = R(a_y + a_h);
		return p;
	}

	// One row's control places across a column [x0, x1] whose row is centred on cy.
	struct RowPlaces
	{
		float labelX, controlX, resetX;
		Rc rail, thumb, number, reset;
	};
	[[nodiscard]] inline RowPlaces Row(float a_x0, float a_x1, float a_cy, float a_fraction, float a_s) noexcept
	{
		RowPlaces r{};
		r.labelX = a_x0 + kLabelX * a_s;
		r.controlX = r.labelX + (kLabelW + kControlGap) * a_s;
		r.resetX = a_x1 - (kResetRight + kResetW) * a_s;
		const float railX1 = std::min(r.controlX + kRailMaxW * a_s, r.resetX - (kControlGap + kNumberW + kControlGap) * a_s);
		r.rail = { R(r.controlX), R(a_cy - kRailH * a_s / 2), R(railX1), R(a_cy + kRailH * a_s / 2) };
		const float tx = R(r.controlX + (railX1 - r.controlX - kThumbW * a_s) * std::clamp(a_fraction, 0.0F, 1.0F));
		r.thumb = { tx, R(a_cy - kThumbH * a_s / 2), R(tx + kThumbW * a_s), R(a_cy + kThumbH * a_s / 2) };
		const float nx = railX1 + kControlGap * a_s;
		r.number = { R(nx), R(a_cy - kNumberH * a_s / 2), R(nx + kNumberW * a_s), R(a_cy + kNumberH * a_s / 2) };
		r.reset = { R(r.resetX), R(a_cy - kResetH * a_s / 2), R(r.resetX + kResetW * a_s), R(a_cy + kResetH * a_s / 2) };
		return r;
	}

	// A sub-fold head (Advanced settings, Developer) inside a card whose column starts at a_x0 (concept DrawFold, depth 1):
	// kHeadH tall, caret centre and bold mixed-case title indented one kSubIndent step past the row label.
	struct SubFoldPlaces
	{
		float caretX, textX, height;
	};
	[[nodiscard]] inline SubFoldPlaces SubFold(float a_x0, float a_s) noexcept
	{
		const float ix = a_x0 + (kLabelX + kSubIndent) * a_s;
		return { ix + kFoldCaretX * a_s, ix + kCaretToText * a_s, kHeadH * a_s };
	}

	// A head bar (page head, top-level fold head) across a pane or column: kHeadInset in from the pane edge.
	[[nodiscard]] inline Rc HeadBar(float a_paneX0, float a_paneX1, float a_y, float a_s) noexcept
	{
		return { R(a_paneX0 + kHeadInset * a_s), R(a_y), R(a_paneX1 - kHeadInset * a_s), R(a_y + kHeadH * a_s) };
	}

	// The hint key cap's width for a key glyph of text width a_textW (px, already scaled).
	[[nodiscard]] inline float KeyCapW(float a_textW, float a_s) noexcept
	{
		return std::max(kKeyMinW * a_s, R(a_textW + kKeyPad * a_s));
	}

	// The hint bar's centre line for a body ending at a_bodyY1: kHintBarGap under it, key cap kKeyH tall.
	[[nodiscard]] inline float HintCy(float a_bodyY1, float a_s) noexcept { return a_bodyY1 + (kHintBarGap + kKeyH / 2) * a_s; }

	// CORE's scroll bar in a kScrollW strip at x over [a_y0, a_y1]: track 6 px (kScrollTrack0..1) with a 1 px edge, thumb
	// kScrollW wide in a 1 px dark line. The thumb follows ImGui's own grab (ScrollbarEx, padding 0), so it sits on the
	// stock grab it paints over.
	struct ScrollPlaces
	{
		Rc track, line, thumb;
	};
	[[nodiscard]] inline ScrollPlaces Scroll(float a_x, float a_y0, float a_y1, float a_visible, float a_contents, float a_scroll,
		float a_minThumb, float a_s) noexcept
	{
		ScrollPlaces r{};
		const float size = std::max(1.0F, a_y1 - a_y0);
		const float win = std::max(std::max(a_contents, a_visible), 1.0F);
		const float h = static_cast<float>(static_cast<int>(std::clamp(size * (a_visible / win), std::min(size, a_minThumb), size)));
		const float max = std::max(1.0F, a_contents - a_visible);
		const float t0 = a_y0 + std::clamp(a_scroll / max, 0.0F, 1.0F) * (size - h);
		r.track = { a_x + kScrollTrack0 * a_s, a_y0, a_x + kScrollTrack1 * a_s, a_y1 };
		r.line = { a_x, t0, a_x + kScrollW * a_s, t0 + h };
		r.thumb = { a_x + a_s, t0 + a_s, a_x + (kScrollW - 1.0F) * a_s, t0 + h - a_s };
		return r;
	}

	// A CORE button's width for its CAPS label of text width a_textW.
	[[nodiscard]] inline float ButtonW(float a_textW, float a_s) noexcept { return R(a_textW + kButtonPad * a_s); }

	// Shader-compile pane look (moved from Fusion's MenuFusionUI.cpp; approved 2026-11-21, pixel-identical).
	[[nodiscard]] inline float Sz(float a_v) noexcept { return std::max(1.0F, R(a_v)); }
	[[nodiscard]] inline Col Tint(Col a_hud, float a_k, float a_a) noexcept
	{
		return Rgba(static_cast<int>(ChR(a_hud) * a_k + 0.5F), static_cast<int>(ChG(a_hud) * a_k + 0.5F),
			static_cast<int>(ChB(a_hud) * a_k + 0.5F), a_a);
	}
	inline constexpr Col kCompilePaneBorder = Rgba(0x18, 0x1c, 0x1d, 1.0F);
	struct CompilePaneLook
	{
		bool brackets;
		Col pane, band, title, text, edge1, edge2, track, trackLine, fill, rimOuter, rimInner;
		float titleSpacing;
	};
	[[nodiscard]] inline CompilePaneLook CompilePaneFor(int a_skin, Col a_hud) noexcept
	{
		if (SanitizeSkin(a_skin) == 0) {
			const Col glass = Tint(a_hud, 30.0F / 255.0F, 0.62F);
			return { true, glass, 0, a_hud, a_hud, Tint(a_hud, 23.0F / 255.0F, 1.0F), Tint(a_hud, 3.0F / 255.0F, 1.0F),
				Tint(a_hud, 14.0F / 255.0F, 0.6F), Tint(a_hud, 77.0F / 255.0F, 1.0F), a_hud, 0, 0, 0.0F };
		}
		return { false, Rgba(0x31, 0x39, 0x3b, 0.8F), Rgba(24, 28, 29, 0.647F), Rgba(0xf5, 0xcb, 0x5b, 1.0F),
			Rgba(0xff, 0xff, 0xcb, 1.0F), Rgba(0, 0, 0, 1.0F), Rgba(0, 0, 0, 0.6F), Rgba(24, 28, 29, 0.45F),
			Rgba(0, 0, 0, 1.0F), Rgba(0xff, 0xff, 0xcb, 1.0F), Rgba(0x9d, 0x8f, 0x62, 1.0F), Rgba(0xfb, 0xeb, 0xa0, 1.0F), 0.6F };
	}
}
