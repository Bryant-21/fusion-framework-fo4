#include "fusionui/modern/SkinCursor.h"
#include "fusionui/modern/SkinWidgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

// The menu skins' cursors (SkinCursor.h). skin::Begin stamps the frame; the cursor is drawn after the client's
// skin::End, so it asks the stamp, not Active().
namespace fusionui::modern::w::skin {
    namespace {
        namespace cur = fusionui::modern::skin::cursor;

        struct Stamp {
            ImGuiContext* ctx = nullptr;
            int frame = -1;
            bool fo4 = true;
        };
        Stamp& St() {
            static Stamp stamp;
            return stamp;
        }

        // A filled shape, turned clockwise for ImGui's anti-aliased fringe.
        void Fill(ImDrawList* a_list, const cur::Pt* a_p, std::size_t a_n, ImVec2 a_o, float a_k, ImU32 a_col) {
            ImVec2 v[cur::kBeamPoints];
            if (a_n > cur::kBeamPoints) return;
            const bool cw = cur::Area2(a_p, a_n) > 0.0F;
            for (std::size_t i = 0; i < a_n; ++i) {
                const cur::Pt& q = a_p[cw ? i : a_n - 1 - i];
                v[i] = {a_o.x + q.x * a_k, a_o.y + q.y * a_k};
            }
            a_list->AddConcavePolyFilled(v, static_cast<int>(a_n), a_col);
        }

        // A radial fill over a shape that is star-shaped about the gradient centre: a fan of rings with the colour
        // taken per vertex, so the gradient's flat end lands on the ring it falls in.
        void Radial(ImDrawList* a_list, const cur::Pt* a_p, std::size_t a_n, cur::Pt a_c, float a_end, ImVec2 a_o, float a_k) {
            if (std::fabs(cur::Area2(a_p, a_n)) < 1.0F) return;
            // Rings 0..kIn sit at fixed distances up to the gradient's end (clamped at the edge), the rest run on to the edge.
            constexpr int kEdge = 12, kRing = 12, kIn = 9;
            const ImVec2 uv = a_list->_Data->TexUvWhitePixel;
            const auto at = [&](cur::Pt a, cur::Pt b, float e, int i) {
                const cur::Pt edge{a.x + (b.x - a.x) * e, a.y + (b.y - a.y) * e};
                const float len = std::hypot(edge.x - a_c.x, edge.y - a_c.y);
                const float split = len > a_end ? a_end / len : 1.0F;
                const float r = i <= kIn ? std::min(1.0F, a_end * static_cast<float>(i) / kIn / std::max(len, 1e-6F))
                                         : split + (1.0F - split) * static_cast<float>(i - kIn) / (kRing - kIn);
                return cur::Pt{a_c.x + (edge.x - a_c.x) * r, a_c.y + (edge.y - a_c.y) * r};
            };
            for (std::size_t s = 0; s < a_n; ++s) {
                const cur::Pt a = a_p[s], b = a_p[(s + 1) % a_n];
                for (int j = 0; j < kEdge; ++j)
                    for (int r = 0; r < kRing; ++r) {
                        const float e0 = static_cast<float>(j) / kEdge, e1 = static_cast<float>(j + 1) / kEdge;
                        const cur::Pt q[4] = {at(a, b, e0, r), at(a, b, e0, r + 1), at(a, b, e1, r + 1), at(a, b, e1, r)};
                        a_list->PrimReserve(6, 4);
                        const auto base = static_cast<ImDrawIdx>(a_list->_VtxCurrentIdx);
                        for (const int i : {0, 1, 2, 0, 2, 3}) a_list->PrimWriteIdx(static_cast<ImDrawIdx>(base + i));
                        for (const auto& p : q)
                            a_list->PrimWriteVtx({a_o.x + p.x * a_k, a_o.y + p.y * a_k}, uv, cur::Radial(p, a_c, a_end, cur::kSecondRingCol));
                    }
            }
        }
    }

    void MarkCursorFrame(bool fo4) {
        auto& s = St();
        s.ctx = ImGui::GetCurrentContext();
        s.frame = ImGui::GetFrameCount();
        s.fo4 = fo4;
    }

    int CursorSkin() {
        const auto& s = St();
        if (!s.ctx || s.ctx != ImGui::GetCurrentContext() || s.frame != ImGui::GetFrameCount()) return -1;
        return s.fo4 ? 0 : 1;
    }

    bool DrawCursor(ImDrawList* list, ImGuiMouseCursor shape, ImVec2 pos, ImU32 hud, float scale) {
        const int skin = CursorSkin();
        if (skin < 0 || !list) return false;
        const float k = scale * cur::kTwip;
        const ImU32 fill = hud | IM_COL32_A_MASK;
        if (shape == ImGuiMouseCursor_TextInput) {
            const ImVec2 o{pos.x - cur::kBeamHot.x * k, pos.y - cur::kBeamHot.y * k};
            if (skin == 0) {
                Fill(list, cur::BeamShape(cur::kFo4BeamRim).p, cur::kBeamPoints, o, k, cur::kFo4RimCol);
                Fill(list, cur::BeamShape(0.0F).p, cur::kBeamPoints, o, k, fill);
            } else {
                Fill(list, cur::BeamShape(cur::kSecondBeamRim).p, cur::kBeamPoints, o, k, cur::kSecondRimCol);
                Fill(list, cur::BeamShape(0.0F).p, cur::kBeamPoints, o, k, cur::kSecondRingCol);
                // The core inset leaves no area at today's stem and caps (as the concept): Radial skips it.
                Radial(list, cur::BeamShape(cur::kSecondBeamCore).p, cur::kBeamPoints, cur::kBeamGradCentre, cur::kBeamGradEnd, o, k);
            }
            return true;
        }
        if (shape != ImGuiMouseCursor_Arrow) return false;
        if (skin == 0) {
            Fill(list, cur::kFo4Rim, std::size(cur::kFo4Rim), pos, k, cur::kFo4RimCol);
            Fill(list, cur::kFo4Fill, std::size(cur::kFo4Fill), pos, k, fill);
        } else {
            Fill(list, cur::kSecondRim, std::size(cur::kSecondRim), pos, k, cur::kSecondRimCol);
            Fill(list, cur::kSecondRing, std::size(cur::kSecondRing), pos, k, cur::kSecondRingCol);
            Radial(list, cur::kSecondCore, std::size(cur::kSecondCore), cur::kGradCentre, cur::kGradEnd, pos, k);
        }
        return true;
    }
}
