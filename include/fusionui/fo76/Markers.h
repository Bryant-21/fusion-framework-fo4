#pragma once
// The fo76 style's quest, target and pet markers, shared by the HUD (compass, world markers, quest tracker) and the map,
// so each case draws the same art everywhere and under every colour scheme. Header-only: every client draws with its
// own copy, and the framework DLL exports nothing new for it.
#include "fusionui/fo76/Theme.h"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace fusionui::fo76::markers {
    enum class Shape : std::uint8_t {
        None,
        QuestSquare,     // a main quest target in the world
        QuestDiamond,    // any other quest target in the world
        DistantDiamond,  // a far, unlabelled quest target in the world
        TargetDiamond,   // thin and flat: people to talk to, recon and targeted enemies
        Star,            // a shared quest, on a stem
        CompassSquare,   // a main quest on the compass and map, on a stem
        CompassDiamond,  // any other quest on the compass and map, on a stem
        DoorSquare,      // a main quest objective behind a door
        DoorDiamond,     // any other objective behind a door
        Paw,             // a pet
    };

    // Compass and map pins: main quests take squares, every other quest diamonds.
    constexpr Shape Pin(bool mainQuest, bool door, bool pet = false) {
        if (pet) return Shape::Paw;
        if (mainQuest) return door ? Shape::DoorSquare : Shape::CompassSquare;
        return door ? Shape::DoorDiamond : Shape::CompassDiamond;
    }

    // `light` is the pin ink, `gold` the world-marker body and the door's edging, `centre` its lit middle. Ring edges
    // and inner lines are opaque under every scheme: if the scene showed through them, the rings would run together.
    // They take `dark` softened by the marker's own ink (PinLine, RingLine).
    struct Inks {
        ImU32 light, gold, centre, dark;
    };
    inline constexpr ImU32 kDark = IM_COL32(0x18, 0x1C, 0x1D, 0xFF);
    constexpr Inks SchemeInks(theme::ColorScheme scheme, ImU32 hud, ImU32 highlight = 0) {
        return {theme::SchemeInk(scheme, theme::Ink, hud, highlight), theme::SchemeInk(scheme, theme::Gold, hud, highlight),
                theme::SchemeInk(scheme, theme::GoldLight, hud, highlight), kDark};
    }

    // The art's box around its anchor, in art units: the centre of free shapes, the stem's foot for pins and doors.
    struct Box {
        float left, top, right, bottom;
    };
    constexpr Box Bounds(Shape shape) {
        switch (shape) {
        case Shape::QuestSquare: return {-8.6F, -8.6F, 8.6F, 8.6F};
        case Shape::QuestDiamond: return {-9.4F, -9.4F, 9.4F, 9.4F};
        case Shape::DistantDiamond: return {-11.6F, -11.6F, 11.6F, 11.6F};
        case Shape::TargetDiamond: return {-5.25F, -8.45F, 5.25F, 8.45F};
        case Shape::Star: return {-13.15F, -45.1F, 13.15F, 0.45F};
        case Shape::CompassSquare: return {-7.3F, -29.8F, 7.3F, 0.0F};
        case Shape::CompassDiamond: return {-8.05F, -30.65F, 8.05F, 0.0F};
        case Shape::DoorSquare: return {-11.225F, -42.08F, 11.225F, 0.45F};
        case Shape::DoorDiamond: return {-11.225F, -44.05F, 11.225F, 0.45F};
        case Shape::Paw: return {-3.5F, -3.6F, 3.5F, 3.6F};
        default: return {};
        }
    }
    // The star's middle above its foot, for a label beside it.
    inline constexpr float kStarCentre = -31.25F;

    namespace detail {
        // Ring fractions of the outer half size: dark edge, body, dark inner line, centre.
        inline constexpr std::array<float, 4> kRings{1.0F, 0.86F, 0.66F, 0.47F};
        inline constexpr float kRoot2 = 1.41421356F;

        // Points in art units, clockwise on screen.
        using Outline = std::vector<ImVec2>;

        // `p` moved in by `d[i]` along each edge i (from point i to the next; a negative distance moves it out), with
        // mitred corners. Inset and original pair point for point, so the strip between them is a quad per edge.
        inline Outline Inset(const Outline& p, const std::vector<float>& d) {
            const auto n = p.size();
            const auto line = [&](std::size_t i) {
                const ImVec2 a = p[i], b = p[(i + 1) % n];
                const float length = std::hypot(b.x - a.x, b.y - a.y);
                const ImVec2 t{(b.x - a.x) / length, (b.y - a.y) / length};
                return std::pair{ImVec2{a.x - t.y * d[i], a.y + t.x * d[i]}, t};
            };
            Outline out(n);
            for (std::size_t i = 0; i < n; ++i) {
                const auto [a, s] = line((i + n - 1) % n);
                const auto [b, t] = line(i);
                const float k = ((b.x - a.x) * t.y - (b.y - a.y) * t.x) / (s.x * t.y - s.y * t.x);
                out[i] = {a.x + s.x * k, a.y + s.y * k};
            }
            return out;
        }
        inline Outline Inset(const Outline& p, float d) { return Inset(p, std::vector<float>(p.size(), d)); }

        // A pin's or door's head (a square or diamond of half size `h` round (0, cy)) from where the stem's left side
        // meets it, `s` left of the middle, round to the stem's right side.
        inline Outline HeadArc(float cy, float h, bool diamond, float s) {
            if (diamond) return {{-s, cy + h - s}, {-h, cy}, {0, cy - h}, {h, cy}, {s, cy + h - s}};
            return {{-s, cy + h}, {-h, cy + h}, {-h, cy - h}, {h, cy - h}, {h, cy + h}, {s, cy + h}};
        }
        // A head inside its outline: the middle, then the half sizes of its light ring, dark inner line and centre.
        struct Head {
            float cy, lit, hole, centre;
            bool diamond;
        };

        using Rectangle = std::array<float, 4>;  // x0, y0, x1, y1
        constexpr Rectangle Grown(Rectangle r, float d) { return {r[0] - d, r[1] - d, r[2] + d, r[3] + d}; }

        inline ImU32 Faded(ImU32 color, float alpha) {
            const auto a = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) * std::clamp(alpha, 0.0F, 1.0F);
            return (color & ~IM_COL32_A_MASK) | (static_cast<ImU32>(a + 0.5F) << IM_COL32_A_SHIFT);
        }
        inline ImU32 Mixed(ImU32 a, ImU32 b, float t) {
            const auto channel = [&](int shift) {
                const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
                return static_cast<ImU32>(x + (y - x) * t + 0.5F) << shift;
            };
            return channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) | channel(IM_COL32_B_SHIFT) | (a & IM_COL32_A_MASK);
        }

        inline ImU32 PinLine(const Inks& inks) { return Mixed(inks.light, inks.dark, 0.5F); }

        inline ImU32 RingLine(const Inks& inks) { return Mixed(inks.gold, inks.dark, 0.7F); }

        struct Pen {
            ImDrawList* list;
            ImVec2 at;
            float unit;
            float alpha;
            ImVec2 P(float x, float y) const { return {at.x + x * unit, at.y + y * unit}; }
            ImU32 C(ImU32 color) const { return Faded(color, alpha); }

            // A square (`diamond` false) or diamond of half size `h` round (cx, cy), corners clockwise from the top.
            std::array<ImVec2, 4> Quad(float cx, float cy, float h, bool diamond) const {
                if (diamond) return {P(cx, cy - h), P(cx + h, cy), P(cx, cy + h), P(cx - h, cy)};
                return {P(cx - h, cy - h), P(cx + h, cy - h), P(cx + h, cy + h), P(cx - h, cy + h)};
            }
            // Drawn as four quads, so a faded marker never darkens where layers would overlap.
            void Ring(const std::array<ImVec2, 4>& outer, const std::array<ImVec2, 4>& inner, ImU32 color) const {
                for (int i = 0; i < 4; ++i) list->AddQuadFilled(outer[i], outer[(i + 1) % 4], inner[(i + 1) % 4], inner[i], C(color));
            }
            // A fan from the middle: the centre-lit fill.
            void Lit(const std::array<ImVec2, 4>& quad, ImU32 middle, ImU32 edge) const {
                const ImVec2 mid{(quad[0].x + quad[2].x) / 2, (quad[0].y + quad[2].y) / 2};
                const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
                list->PrimReserve(12, 5);
                const auto base = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
                list->PrimWriteVtx(mid, uv, C(middle));
                for (const auto& corner : quad) list->PrimWriteVtx(corner, uv, C(edge));
                for (int i = 0; i < 4; ++i) {
                    list->PrimWriteIdx(base);
                    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + i));
                    list->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (i + 1) % 4));
                }
            }
            // Dark edge, body ring, dark inner line and a centre lit from `middle` to `body`.
            void Rings(float cx, float cy, float h, bool diamond, ImU32 body, ImU32 middle, ImU32 dark) const {
                const auto ring = [&](int i) { return Quad(cx, cy, h * kRings[i], diamond); };
                Ring(ring(0), ring(1), dark);
                Ring(ring(1), ring(2), body);
                Ring(ring(2), ring(3), dark);
                Lit(ring(3), middle, body);
            }
            void Rect(float x0, float y0, float x1, float y1, ImU32 color) const { list->AddRectFilled(P(x0, y0), P(x1, y1), C(color)); }
            // The frame between rectangle `o` and rectangle `i` inside it.
            void Between(const Rectangle& o, const Rectangle& i, ImU32 color) const {
                Rect(o[0], o[1], o[2], i[1], color);
                Rect(o[0], i[3], o[2], o[3], color);
                Rect(o[0], i[1], i[0], i[3], color);
                Rect(i[2], i[1], o[2], i[3], color);
            }
            // A light band from `o` in to `i`, edged `e` in gold on both sides.
            void Edged(const Rectangle& o, const Rectangle& i, float e, ImU32 light, ImU32 gold) const {
                Between(Grown(o, e), o, gold);
                Between(o, i, light);
                Between(i, Grown(i, -e), gold);
            }
            // Filled, or a ring whose hole is `hole` of the radii.
            void Ellipse(float cx, float cy, float rx, float ry, ImU32 color, float hole = 0.0F) const {
                constexpr int kSides = 16;
                std::array<ImVec2, kSides> outer, inner;
                for (int i = 0; i < kSides; ++i) {
                    const float angle = 6.2831853F * static_cast<float>(i) / kSides;
                    outer[i] = P(cx + rx * std::cos(angle), cy + ry * std::sin(angle));
                    inner[i] = P(cx + rx * hole * std::cos(angle), cy + ry * hole * std::sin(angle));
                }
                if (hole <= 0) return list->AddConvexPolyFilled(outer.data(), kSides, C(color));
                for (int i = 0; i < kSides; ++i) list->AddQuadFilled(outer[i], outer[(i + 1) % kSides], inner[(i + 1) % kSides], inner[i], C(color));
            }

            ImVec2 P(ImVec2 p) const { return P(p.x, p.y); }
            // The strip between an outline and its inset; an edge left in place (no width) draws nothing.
            void Band(const Outline& outer, const Outline& inner, ImU32 color) const {
                for (std::size_t i = 0, n = outer.size(); i < n; ++i) {
                    const auto j = (i + 1) % n;
                    const ImVec2 a = outer[i], b = outer[j], c = inner[j], d = inner[i];
                    if (std::fabs((c.x - a.x) * (d.y - b.y) - (d.x - b.x) * (c.y - a.y)) < 1e-4F) continue;
                    list->AddQuadFilled(P(a), P(b), P(c), P(d), C(color));
                }
            }
            void Fill(const Outline& p, ImU32 color) const {
                Outline points(p.size());
                std::ranges::transform(p, points.begin(), [this](ImVec2 q) { return P(q); });
                list->AddConcavePolyFilled(points.data(), static_cast<int>(points.size()), C(color));
            }
            // The stem's light below a head: `inner` points `left` (the stem's left side, low) and `left + 1` (where it
            // meets the head), their match `right - 1` and `right`, and a diamond's lowest corner between them, so it
            // meets the head's light ring edge to edge.
            void StemLight(const Outline& inner, std::size_t left, std::size_t right, const Head& head, ImU32 light) const {
                Outline core{inner[left], inner[left + 1]};
                if (head.diamond) core.push_back({0, head.cy + head.lit});
                core.insert(core.end(), {inner[right - 1], inner[right]});
                Fill(core, light);
            }
            void HeadRings(const Head& head, ImU32 light, ImU32 dark, ImU32 hollow) const {
                const auto quad = [&](float h) { return Quad(0, head.cy, h, head.diamond); };
                Ring(quad(head.lit), quad(head.hole), light);
                if (hollow) return Lit(quad(head.hole), hollow, hollow);
                Ring(quad(head.hole), quad(head.centre), dark);
                Lit(quad(head.centre), light, light);
            }
        };
    }

    // `at` in pixels, `unit` pixels per art unit (Bounds gives the art's size). `hollow`: a pin's or door's head, and the door, are dark
    // inside their outlines.
    inline void Draw(ImDrawList* list, Shape shape, ImVec2 at, float unit, const Inks& inks, float alpha = 1.0F, bool hollow = false) {
        const detail::Pen pen{list, at, unit, alpha};
        const ImU32 inside = hollow ? inks.dark : 0;
        switch (shape) {
        case Shape::QuestSquare: return pen.Rings(0, 0, 8.6F, false, inks.gold, inks.centre, detail::RingLine(inks));
        case Shape::QuestDiamond: return pen.Rings(0, 0, 9.4F, true, inks.gold, inks.centre, detail::RingLine(inks));
        case Shape::DistantDiamond: return pen.Rings(0, 0, 11.6F, true, detail::Mixed(inks.gold, inks.dark, 0.5F), inks.centre, inks.dark);
        case Shape::TargetDiamond: {
            const auto quad = std::array{pen.P(0, -8.45F), pen.P(5.25F, 0), pen.P(0, 8.45F), pen.P(-5.25F, 0)};
            list->AddQuadFilled(quad[0], quad[1], quad[2], quad[3], pen.C(inks.light));
            return;
        }
        // Stemmed art is one piece: a single edge runs round head and stem, and the light runs unbroken from the stem
        // into the head, so the head never reads as a separate badge on a stick.
        case Shape::CompassSquare:
        case Shape::CompassDiamond: {
            const bool diamond = shape == Shape::CompassDiamond;
            const float e = diamond ? 0.78F : 0.9F, h = diamond ? 8.05F : 7.3F, s = diamond ? 1.7F : 1.825F;
            const detail::Head head{diamond ? -22.6F : -22.5F, diamond ? h - e * detail::kRoot2 : h - e, diamond ? 5.38F : 4.9F,
                                    diamond ? 3.43F : 3.125F, diamond};
            auto outline = detail::HeadArc(head.cy, h, diamond, s);
            outline.insert(outline.begin(), ImVec2{-s, 0});
            outline.push_back({s, 0});
            std::vector<float> edges(outline.size(), e);
            edges.back() = 0;  // the foot
            const auto inner = detail::Inset(outline, edges);
            pen.Band(outline, inner, detail::PinLine(inks));
            pen.StemLight(inner, 0, outline.size() - 1, head, inks.light);
            pen.HeadRings(head, inks.light, detail::PinLine(inks), inside);
            return;
        }
        case Shape::DoorSquare:
        case Shape::DoorDiamond: {
            // Door frame, stem and head in one gold edge; the door itself stays see-through.
            const bool diamond = shape == Shape::DoorDiamond;
            constexpr float e = 0.45F, w = 10.775F + e, top = -28.3F - e, bottom = e, s = 0.85F + e;
            const float lit = diamond ? 6.88F : 5.1F;
            const detail::Head head{-36.53F, lit, diamond ? 5.33F : 3.9F, diamond ? 3.75F : 2.675F, diamond};
            detail::Outline outline{{-w, bottom}, {-w, top}, {-s, top}};
            const auto arc = detail::HeadArc(head.cy, lit + (diamond ? e * detail::kRoot2 : e), diamond, s);
            outline.insert(outline.end(), arc.begin(), arc.end());
            const auto right = outline.size();
            outline.insert(outline.end(), {ImVec2{s, top}, ImVec2{w, top}, ImVec2{w, bottom}});
            const auto inner = detail::Inset(outline, e);
            pen.Band(outline, inner, inks.gold);
            constexpr detail::Rectangle hole{-8.7F, -26.15F, 8.7F, -2.05F};
            if (hollow) pen.Rect(hole[0], hole[1], hole[2], hole[3], inks.dark);
            pen.Between({-w + e, top + e, w - e, bottom - e}, hole, inks.light);
            pen.Between(hole, detail::Grown(hole, -e), inks.gold);
            pen.StemLight(inner, 2, right, head, inks.light);
            pen.HeadRings(head, inks.light, detail::PinLine(inks), inside);
            pen.Edged({-6.5F, -23.65F, 6.5F, -17.3F}, {-4.425F, -21.55F, 4.425F, -19.4F}, e, inks.light, inks.gold);
            pen.Ellipse(5.225F, -12.45F, 1.5F + e, 1.5F + e, inks.gold, 1.5F / (1.5F + e));
            pen.Ellipse(5.225F, -12.45F, 1.5F, 1.5F, inks.light);
            return;
        }
        case Shape::Star: {
            // The stem runs up into the star's lower notch, one gold edge round both.
            constexpr float s = 0.725F;
            detail::Outline light;
            for (int i = 0; i < 10; ++i) {
                const float angle = -1.5707963F + 3.14159265F * static_cast<float>(i) / 5;
                const float r = i % 2 ? 5.13F : 12.5F;
                const ImVec2 p{r * std::cos(angle), kStarCentre + r * std::sin(angle)};
                if (i != 5) {
                    light.push_back(p);
                    continue;
                }
                const ImVec2 q = light.back();
                const float y = q.y + (q.x - s) / q.x * (p.y - q.y);  // where the notch's sides cross the stem
                light.insert(light.end(), {ImVec2{s, y}, ImVec2{s, 0}, ImVec2{-s, 0}, ImVec2{-s, y}});
            }
            pen.Band(detail::Inset(light, -0.45F), light, inks.gold);
            pen.Fill(light, inks.light);
            return;
        }
        case Shape::Paw:
            pen.Ellipse(0, 1.3F, 2.2F, 1.8F, inks.gold);
            pen.Ellipse(-2.55F, -0.95F, 0.85F, 1.05F, inks.gold);
            pen.Ellipse(-0.95F, -2.55F, 0.9F, 1.15F, inks.gold);
            pen.Ellipse(0.95F, -2.55F, 0.9F, 1.15F, inks.gold);
            pen.Ellipse(2.55F, -0.95F, 0.85F, 1.05F, inks.gold);
            return;
        default: return;
        }
    }

    // A world marker's flat outline, for the pulse that grows out from behind it.
    inline void Silhouette(ImDrawList* list, Shape shape, ImVec2 at, float unit, ImU32 color) {
        if (shape != Shape::QuestSquare && shape != Shape::QuestDiamond) return;
        const detail::Pen pen{list, at, unit, 1.0F};
        const auto quad = pen.Quad(0, 0, shape == Shape::QuestSquare ? 8.6F : 9.4F, shape == Shape::QuestDiamond);
        list->AddQuadFilled(quad[0], quad[1], quad[2], quad[3], color);
    }
}
