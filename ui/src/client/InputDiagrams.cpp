#include "client/KeybindingsView.h"
#include "kit/Localization.h"
#include "fusionui/modern/Widgets.h"
#include "core/PadFamily.h"
#include "kit/PadArt.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace fusionui::keys {
    namespace {
        namespace t=modern::theme;
        // A button's hit area in its art's source units: a circle (x, y, radius w) or a box (x, y, w, h).
        struct Hit { int code; float x, y, w, h; bool round; };
        // assets/pads/<set>/controller.png: the source art cropped to the box x, y, w, h.
        struct Art {
            float x, y, w, h;
            std::array<Hit, 2> triggers;
            std::array<Hit, 14> buttons;
            const char* note;
        };
        // Zacksly's Xbox Series "Outline White", in its 4096 x 2160 SVG's units.
        constexpr Art kXbox{1168, 463, 1761, 1235, {Hit{280, 1480, 300, 260, 120, false}, Hit{281, 2356, 300, 260, 120, false}},
            {Hit{274, 1443, 482, 300, 140, false}, Hit{275, 2353, 482, 300, 140, false},
             Hit{272, 1602.26F, 815.86F, 94.87F, 0, true}, Hit{273, 2275.88F, 1073.0F, 94.87F, 0, true},
             Hit{271, 1921.91F, 808.15F, 40.03F, 0, true}, Hit{270, 2173.03F, 808.15F, 40.03F, 0, true},
             Hit{279, 2490.79F, 695.37F, 57.76F, 0, true}, Hit{278, 2375.95F, 810.21F, 57.76F, 0, true},
             Hit{277, 2605.63F, 810.52F, 57.76F, 0, true}, Hit{276, 2490.79F, 925.05F, 57.76F, 0, true},
             Hit{266, 1778.41F, 959.48F, 76, 94, false}, Hit{267, 1778.41F, 1129.48F, 76, 94, false},
             Hit{268, 1684.41F, 1053.48F, 94, 76, false}, Hit{269, 1854.41F, 1053.48F, 94, 76, false}},
            "Sticks: L3 / R3 press. Guide / Share are system buttons."};
        // Amanz's "playstation-controller-outlined" (CC0), in its 1024 x 768 PNG's pixels. Back is Share; the touchpad is unused.
        constexpr Art kPlayStation{48, 88, 928, 591, {Hit{280, 172, 4, 137, 63, false}, Hit{281, 719, 4, 137, 63, false}},
            {Hit{274, 178, 100, 125, 40, false}, Hit{275, 722, 100, 128, 40, false},
             Hit{272, 373.5F, 399, 61, 0, true}, Hit{273, 653.5F, 399, 61, 0, true},
             Hit{271, 352, 208, 32, 66, false}, Hit{270, 641, 208, 33, 66, false},
             Hit{279, 794.5F, 214.5F, 29.5F, 0, true}, Hit{278, 739.5F, 268.5F, 29.5F, 0, true},
             Hit{277, 850.5F, 268.5F, 29.5F, 0, true}, Hit{276, 794.5F, 324.5F, 29.5F, 0, true},
             Hit{266, 200, 193, 54, 53, false}, Hit{267, 200, 290, 56, 54, false},
             Hit{268, 153, 240, 53, 54, false}, Hit{269, 250, 240, 54, 56, false}},
            "Sticks: L3 / R3 press. The touchpad and PS button are not used."};
        // Gamepad key codes 266-281 (DIK-style, after the mouse) in FUSIONUI_PAD_* order.
        std::uint32_t PadOf(int code) {
            constexpr std::uint32_t pads[]{FUSIONUI_PAD_DPAD_UP,FUSIONUI_PAD_DPAD_DOWN,FUSIONUI_PAD_DPAD_LEFT,FUSIONUI_PAD_DPAD_RIGHT,
                FUSIONUI_PAD_START,FUSIONUI_PAD_BACK,FUSIONUI_PAD_LS,FUSIONUI_PAD_RS,FUSIONUI_PAD_LB,FUSIONUI_PAD_RB,
                FUSIONUI_PAD_A,FUSIONUI_PAD_B,FUSIONUI_PAD_X,FUSIONUI_PAD_Y,FUSIONUI_PAD_LT,FUSIONUI_PAD_RT};
            return code>=266 && code<=281 ? pads[code-266] : common::kNoPad;
        }
        std::vector<ImVec2> Bezier(std::initializer_list<ImVec2> points) {
            std::vector<ImVec2> result{*points.begin()};
            for (std::size_t segment=1; segment+2<points.size(); segment+=3) {
                const auto* p=points.begin()+segment;
                const auto start=result.back();
                for (int i=1; i<=12; ++i) {
                    const float u=static_cast<float>(i)/12, v=1-u;
                    result.push_back({v*v*v*start.x+3*v*v*u*p[0].x+3*v*u*u*p[1].x+u*u*u*p[2].x,
                        v*v*v*start.y+3*v*v*u*p[0].y+3*v*u*u*p[1].y+u*u*u*p[2].y});
                }
            }
            return result;
        }
        std::vector<ImVec2> Transform(std::vector<ImVec2> points,ImVec2 origin,float scale) {
            for (auto& p : points) { p.x=origin.x+p.x*scale; p.y=origin.y+p.y*scale; } return points;
        }
        void DrawShape(std::vector<ImVec2> points,ImU32 fill,ImU32 border,float thickness=1.0F) {
            const auto window=ImGui::GetWindowPos();
            for (auto& p : points) { p.x+=window.x; p.y+=window.y; }
            auto* draw=ImGui::GetWindowDrawList();
            draw->AddConcavePolyFilled(points.data(),static_cast<int>(points.size()),fill);
            draw->AddPolyline(points.data(),static_cast<int>(points.size()),border,ImDrawFlags_Closed,thickness);
        }
        std::vector<ImVec2> Box(float x,float y,float width,float height) {
            return {{x,y},{x+width,y},{x+width,y+height},{x,y+height}};
        }
    }
    void View::DiagramButton(const Snapshot& snapshot,const std::vector<std::size_t>& visible,int code,
                             const std::vector<ImVec2>& shape,const char* label,std::uint32_t pad) {
        auto a=shape.front(), b=a;
        for (const auto p : shape) { a.x=std::min(a.x,p.x); a.y=std::min(a.y,p.y); b.x=std::max(b.x,p.x); b.y=std::max(b.y,p.y); }
        ImGui::SetCursorPos(a); ImGui::PushID(code);
        const bool clicked=ImGui::InvisibleButton("##shape",{b.x-a.x,b.y-a.y},ImGuiButtonFlags_EnableNav);
        if (clicked) { selectedKey_=code; diagramClicked_=true; }
        auto level=Collision::None; std::vector<std::size_t> rows;
        for (const auto i : visible) if (snapshot.bindings[i].key==code) { rows.push_back(i); level=std::max(level,levels_[i]); }
        const auto edge=level==Collision::Overlap ? t::Error : level==Collision::Possible ? t::Warn : rows.empty() ? t::Border : t::Accent;
        const auto fill=level==Collision::Overlap ? t::ErrorFill : level==Collision::Possible ? t::WarnFill : rows.empty() ? t::Background : t::AccentSoft;
        const bool active=selectedKey_==code || ImGui::IsItemHovered() || ImGui::IsItemFocused();
        // A button on the controller art keeps the art's own outline until it is bound, hovered or picked.
        const bool onArt=pad!=common::kNoPad && !*label;
        if (!onArt || !rows.empty() || active)
            DrawShape(shape,onArt && rows.empty() ? IM_COL32(0,0,0,0) : fill,active ? t::Text : edge,selectedKey_==code ? 2.0F : 1.3F);
        const auto window=ImGui::GetWindowPos();
        auto* draw=ImGui::GetWindowDrawList();
        const ImU32 ink=rows.empty() ? t::Muted : t::Text;
        float textLeft=a.x;
        // On the art the outline is the button; its glyph is in the side list.
        if (pad!=common::kNoPad && !onArt) {
            const float radius=std::min(b.x-a.x,b.y-a.y)*0.22F;
            const float glyphWidth=common::PadGlyphWidth(radius,pad);
            common::PadGlyph(draw,{window.x+a.x+t::Px(8)+glyphWidth/2,window.y+(a.y+b.y)/2},radius,pad,ink);
            textLeft=a.x+t::Px(16)+glyphWidth;
        }
        if (*label) {
            const float fontSize=std::min(t::Px(14),(b.y-a.y)*0.44F);
            ImGui::PushFont(t::CurrentFonts().body,fontSize);
            const auto size=ImGui::CalcTextSize(label);
            const float margin=std::min(3.0F,(b.x-a.x)*0.04F);
            const float x=pad!=common::kNoPad ? textLeft : a.x+std::max(3.0F,(b.x-a.x-size.x)/2);
            draw->PushClipRect({window.x+a.x+margin,window.y+a.y},{window.x+b.x-margin,window.y+b.y},true);
            draw->AddText({window.x+x,window.y+a.y+(b.y-a.y-size.y)/2},ink,label);
            draw->PopClipRect(); ImGui::PopFont();
        }
        if (rows.size()>1) draw->AddCircleFilled({window.x+b.x-5,window.y+a.y+5},2.5F,edge);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::BeginTooltip(); ImGui::TextUnformatted(KeyName(code).c_str());
            if (rows.empty()) ImGui::TextDisabled("%s", localization::Text("No discovered binding in this filter").c_str());
            for (const auto row : rows) {
                const auto& item=snapshot.bindings[row];
                ImGui::Text("%s / %s",localization::Text(item.label).c_str(),localization::Text(item.source).c_str());
                ImGui::TextDisabled("%s / %s",localization::Text(item.trigger).c_str(),ChordName(item).c_str());
            }
            ImGui::EndTooltip();
        }
        ImGui::PopID();
    }
    void View::Mouse(const Snapshot& snapshot,const std::vector<std::size_t>& visible,ImVec2 origin,float scale) {
        const auto transform=[&](std::vector<ImVec2> points) { return Transform(std::move(points),origin,scale); };
        auto body=Bezier({{55,5},{24,5},{10,30},{10,65},{10,108},{8,147},{32,166},{45,177},{65,177},{78,166},
            {102,147},{100,108},{100,65},{100,30},{86,5},{55,5}});
        DrawShape(transform(std::move(body)),t::Input,t::Muted,1.5F);
        DiagramButton(snapshot,visible,256,transform(Bezier({{52,8},{26,8},{14,31},{14,64},{21,76},{38,80},{52,77},
            {52,55},{52,30},{52,8}})),"1");
        DiagramButton(snapshot,visible,257,transform(Bezier({{58,8},{84,8},{96,31},{96,64},{89,76},{72,80},{58,77},
            {58,55},{58,30},{58,8}})),"2");
        auto wheel=Bezier({{50,28},{50,21},{60,21},{60,28},{60,41},{60,44},{60,49},{60,56},{50,56},{50,49},
            {50,42},{50,35},{50,28}});
        DiagramButton(snapshot,visible,258,transform(std::move(wheel)),"3");
        DiagramButton(snapshot,visible,259,transform(Bezier({{9,83},{3,83},{3,107},{9,107},{14,107},{14,83},{9,83}})),"4");
        DiagramButton(snapshot,visible,260,transform(Bezier({{9,113},{3,113},{3,137},{9,137},{14,137},{14,113},{9,113}})),"5");
        DiagramButton(snapshot,visible,264,transform(Box(108,30,31,32)),"+");
        DiagramButton(snapshot,visible,265,transform(Box(108,66,31,32)),"-");
        const auto window=ImGui::GetWindowPos();
        ImGui::GetWindowDrawList()->AddText(t::CurrentFonts().body,12*scale,{window.x+origin.x+108*scale,window.y+origin.y+14*scale},t::Muted,"Wheel");
    }
    void View::Controller(const Snapshot& snapshot,const std::vector<std::size_t>& visible,float width,float height) {
        const bool playstation=core::CurrentPadFamily().load(std::memory_order_relaxed)==core::PadFamily::PlayStation;
        const auto& art=playstation ? kPlayStation : kXbox;
        const float scale=std::min({t::Px(640)/art.w,width*0.54F/art.w,(height-t::Px(76))/art.h});
        const ImVec2 origin{(width-art.w*scale)/2,t::Px(50)};
        const auto local=[&](float x,float y) { return ImVec2{origin.x+(x-art.x)*scale,origin.y+(y-art.y)*scale}; };
        const auto shape=[&](const Hit& hit) {
            if (!hit.round) { const auto at=local(hit.x,hit.y); return Box(at.x,at.y,hit.w*scale,hit.h*scale); }
            std::vector<ImVec2> points;
            for (int i=0; i<32; ++i) {
                const float a=static_cast<float>(i)*6.2831853F/32;
                points.push_back(local(hit.x+hit.w*std::cos(a),hit.y+hit.w*std::sin(a)));
            }
            return points;
        };
        const auto window=ImGui::GetWindowPos();
        auto* draw=ImGui::GetWindowDrawList();
        const auto from=local(art.x,art.y), to=local(art.x+art.w,art.y+art.h);
        common::padart::DrawControllerOutline(draw,{window.x+from.x,window.y+from.y},{window.x+to.x,window.y+to.y},t::Muted,playstation);
        // The art is a front view: the triggers get boxes of their own above the bumpers.
        for (const auto& hit : art.triggers) {
            DrawShape(shape(hit),t::Surface,t::Border);
            DiagramButton(snapshot,visible,hit.code,shape(hit),"",PadOf(hit.code));
            const auto centre=local(hit.x+hit.w/2,hit.y+hit.h/2);
            common::PadGlyph(draw,{window.x+centre.x,window.y+centre.y},hit.h*scale*0.3F,PadOf(hit.code),t::Text);
        }
        for (const auto& hit : art.buttons) DiagramButton(snapshot,visible,hit.code,shape(hit),"",PadOf(hit.code));
        const int left[]{280,274,272,271,266,268,269,267}, right[]{281,275,279,278,270,277,276,273};
        const float side=std::max(t::Px(100),origin.x-t::Px(18)), rowHeight=(height-t::Px(24))/8;
        for (int column=0; column<2; ++column) for (int row=0; row<8; ++row) {
            const int code=column ? right[row] : left[row];
            std::string action="None in filter", activation; std::size_t count{};
            for (const auto i : visible) if (snapshot.bindings[i].key==code) {
                if (!count) { action=snapshot.bindings[i].label; activation=snapshot.bindings[i].trigger; }
                else if (activation!=snapshot.bindings[i].trigger) activation="mixed";
                ++count;
            }
            if (count>1) action+=" (+"+std::to_string(count-1)+")";
            const auto label=KeyName(code)+(activation.empty() ? "" : " / "+activation)+"\n"+action;
            const float x=column ? width-side-t::Px(8) : t::Px(8), y=t::Px(8)+row*rowHeight;
            ImGui::PushID(column+1);
            DiagramButton(snapshot,visible,code,Box(x,y,side,rowHeight-t::Px(4)),label.c_str(),PadOf(code));
            ImGui::PopID();
        }
        const char* note=art.note;
        ImGui::PushFont(t::CurrentFonts().body,t::Px(11));
        const auto text=ImGui::CalcTextSize(note);
        draw->AddText({window.x+(width-text.x)/2,window.y+height-t::Px(12)},t::Faint,note);
        ImGui::PopFont();
    }
}
