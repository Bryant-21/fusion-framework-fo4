#pragma once

#include "fusionui/modern/Skin.h"

#include <cstddef>

// The menu skins' mouse cursors, approved 2026-11-22 (concept v3). Shapes are in twips (1/20 px at 720 lines; callers
// scale by max(1, height / 720)), the arrow's point is the hotspot (0, 0).
// FO4 skin: the vanilla menu arrow (Interface\CursorMenu.swf, shape 1): a black rim, the fill in the HUD colour.
// Second skin: its menu arrow redrawn from the same numbers: a 181c1d rim, an f5cb5b ring, a radial core ffffcb -> f5cb5b.
// The text cursor is a simple I-beam built from the same parts; its hotspot is its centre.
// Engine-free so a host check can pin it; w::skin::DrawCursor (SkinWidgets.h) draws it.
namespace fusionui::modern::skin::cursor
{
	struct Pt
	{
		float x, y;
	};

	inline constexpr float kTwip = 1.0F / 20.0F;

	inline constexpr Pt kFo4Rim[] = { { 179, 377 }, { -44, -40 }, { -42, -42 }, { 391, 165 } };
	inline constexpr Pt kFo4Fill[] = { { 0, 0 }, { 357, 171 }, { 184, 344 } };

	inline constexpr Pt kSecondRim[] = { { 443, 211 }, { 288, 278 }, { 219, 429 }, { -88, -81 }, { -85, -85 } };
	inline constexpr Pt kSecondRing[] = { { 394, 202 }, { 267, 257 }, { 210, 381 }, { -42, -38 }, { -39, -41 } };
	inline constexpr Pt kSecondCore[] = { { 259, 247 }, { 373, 201 }, { -19, -23 }, { -21, -21 }, { 209, 359 } };

	// The core's radial fill: kInner at the centre, kOuter from kGradEnd twips out (gradient radius x ratio 234 / 255).
	inline constexpr Col kSecondRimCol = Rgba(0x18, 0x1C, 0x1D);
	inline constexpr Col kSecondRingCol = Rgba(0xF5, 0xCB, 0x5B);
	inline constexpr Col kSecondInner = Rgba(0xFF, 0xFF, 0xCB);
	inline constexpr Col kFo4RimCol = Rgba(0, 0, 0);
	inline constexpr Pt kGradCentre{ 131, 125 };
	inline constexpr float kGradRadius = 16384.0F * 0.0118560791015625F;
	inline constexpr float kGradEnd = kGradRadius * 234.0F / 255.0F;

	// I-beam: 160 x 360 twips, stem 40, caps 40. The rim is the shape grown by kRim, the core the shape shrunk by kCore.
	inline constexpr float kBeamW = 160.0F, kBeamH = 360.0F, kBeamStem = 40.0F, kBeamCap = 40.0F;
	inline constexpr float kFo4BeamRim = -44.0F, kSecondBeamRim = -46.0F, kSecondBeamCore = 20.0F;
	inline constexpr Pt kBeamHot{ kBeamW / 2.0F, kBeamH / 2.0F };
	inline constexpr Pt kBeamGradCentre{ 80, 180 };
	inline constexpr float kBeamGradEnd = kGradEnd * 1.2F;
	inline constexpr std::size_t kBeamPoints = 12;

	struct Beam
	{
		Pt p[kBeamPoints];
	};
	[[nodiscard]] constexpr Beam BeamShape(float a_inset) noexcept
	{
		const float i = a_inset, w = kBeamW, h = kBeamH, s = kBeamStem / 2.0F, c = kBeamCap, m = kBeamW / 2.0F;
		return { { { i, i }, { w - i, i }, { w - i, c - i }, { m + s - i, c - i }, { m + s - i, h - c + i }, { w - i, h - c + i },
			{ w - i, h - i }, { i, h - i }, { i, h - c + i }, { m - s + i, h - c + i }, { m - s + i, c - i }, { i, c - i } } };
	}

	// Twice the signed area (screen space, y down): > 0 = clockwise, as ImGui's anti-aliased fill wants.
	[[nodiscard]] constexpr float Area2(const Pt* a_p, std::size_t a_n) noexcept
	{
		float s = 0.0F;
		for (std::size_t k = 0; k < a_n; ++k) {
			const Pt& u = a_p[k];
			const Pt& v = a_p[(k + 1) % a_n];
			s += u.x * v.y - v.x * u.y;
		}
		return s;
	}

	// The radial fill at a point (twips): kInner at the centre to the outer colour at a_end, flat past it.
	[[nodiscard]] inline Col Radial(Pt a_at, Pt a_centre, float a_end, Col a_outer) noexcept
	{
		const float dx = a_at.x - a_centre.x, dy = a_at.y - a_centre.y;
		const float t = std::min(1.0F, std::sqrt(dx * dx + dy * dy) / a_end);
		const auto mix = [t](int a, int b) { return static_cast<int>(static_cast<float>(a) + static_cast<float>(b - a) * t + 0.5F); };
		return Rgba(mix(ChR(kSecondInner), ChR(a_outer)), mix(ChG(kSecondInner), ChG(a_outer)), mix(ChB(kSecondInner), ChB(a_outer)));
	}
}
