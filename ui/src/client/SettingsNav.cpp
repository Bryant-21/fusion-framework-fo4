#include "client/SettingsNav.h"
#include "fusionui/Common.h"

#include <imgui_internal.h>

namespace fusionui::client::settingsnav {
    namespace {
        struct State {
            int frame{-1};
            ImGuiWindow* sidebar{};
            ImGuiWindow* body{};
            ImGuiID selected{};
            ImGuiWindow* selectedWindow{};
            ImRect selectedRect;
            ImGuiID selectedScope{};
            ImGuiID lastBodyWindow{};  // the body window that last held focus; it keeps its own last item
            ImGuiID search{};
            ImGuiWindow* searchRoot{};
        };

        bool otherMod{};
        bool linkPressed{};

        State& Current() { return common::ContextSlot<State>(); }

        bool Inside(const ImGuiWindow* window, const ImGuiWindow* root) {
            for (; window; window = window->ParentWindow)
                if (window == root) return true;
            return false;
        }

        bool FocusSelected(const State& s) {
            if (!s.selected) return false;
            ImGuiWindow* root = s.selectedWindow->RootWindowForNav;
            ImGui::FocusWindow(root);
            ImGui::SetNavID(s.selected, ImGuiNavLayer_Main, s.selectedScope, ImGui::WindowRectAbsToRel(root, s.selectedRect));
            ImGui::ScrollToRectEx(s.selectedWindow, s.selectedRect, ImGuiScrollFlags_KeepVisibleEdgeY);
            ImGui::SetNavCursorVisibleAfterMove();
            return true;
        }

        // The search box sits right of the sidebar's top, and the body's own edge stops ImGui, so neither reaches it
        // with Up. Only the id is set: ImGui fills the rect and focus scope when the field is drawn next frame.
        void FocusSearch(const State& s) {
            if (!s.search || !s.searchRoot) return;
            ImGui::FocusWindow(s.searchRoot);
            ImGui::SetNavID(s.search, ImGuiNavLayer_Main, 0, ImRect());
            ImGui::SetNavCursorVisibleAfterMove();
        }

        bool IsPageChild(const ImGuiWindow* child, const State& s) {
            return child->Active && (child->Flags & ImGuiWindowFlags_ChildWindow) && !(child->ChildFlags & ImGuiChildFlags_NavFlattened) &&
                   child->DC.NavLayersActiveMask && child != s.body && Inside(child, s.body);
        }

        // A page child reached as one nav item: press A on it for the player, so ImGui enters it at its last focused
        // control (or its first). Its init request only resolves while the child's items are drawn, hence next frame.
        void EnterChildUnderNav(const State& s) {
            ImGuiContext& g = *GImGui;
            if (!g.NavId) return;
            for (const ImGuiWindow* child : g.Windows)
                if (child->ChildId == g.NavId && IsPageChild(child, s)) {
                    ImGui::ActivateItemByID(g.NavId);
                    return;
                }
        }

        // ImGui's own Right from the sidebar scores a tall page child as "below" and finds nothing, so pick the target:
        // the control focused last in the body, else the page's top child (entered at its first control).
        bool EnterBody(const State& s) {
            ImGuiContext& g = *GImGui;
            if (ImGuiWindow* last = ImGui::FindWindowByID(s.lastBodyWindow); last && last->Active && Inside(last, s.body) && last->NavLastIds[0]) {
                ImGui::FocusWindow(last);
                ImGui::SetNavCursorVisibleAfterMove();
                return true;
            }
            const ImGuiWindow* top = nullptr;
            for (const ImGuiWindow* child : g.Windows)
                if (child->ParentWindow == s.body && IsPageChild(child, s) &&
                    (!top || child->Pos.y < top->Pos.y))
                    top = child;
            if (!top) return false;
            ImGui::ActivateItemByID(top->ChildId);
            return true;
        }

        const ImGuiNavItemData* MoveHit() {
            ImGuiContext& g = *GImGui;
            return g.NavMoveResultLocal.ID ? &g.NavMoveResultLocal : g.NavMoveResultOther.ID ? &g.NavMoveResultOther : nullptr;
        }
    }

    void BeginSidebar() {
        auto& s = Current();
        s.frame = ImGui::GetFrameCount();
        s.sidebar = ImGui::GetCurrentWindow();
        s.selected = 0;
    }

    void BeginBody() { Current().body = ImGui::GetCurrentWindow(); }

    void NoteSearch(unsigned int id) {
        auto& s = Current();
        s.search = id;
        s.searchRoot = ImGui::GetCurrentWindow()->RootWindowForNav;
    }

    void NoteSelected() {
        ImGuiContext& g = *GImGui;
        auto& s = Current();
        if (s.frame != g.FrameCount || !Inside(g.CurrentWindow, s.sidebar)) return;
        s.selected = g.LastItemData.ID;
        s.selectedWindow = g.CurrentWindow;
        s.selectedRect = g.LastItemData.NavRect;
        s.selectedScope = g.CurrentFocusScopeId;
    }

    void BeginOtherMod() {
        otherMod = true;
        linkPressed = false;
    }

    bool EndOtherMod() {
        otherMod = false;
        return linkPressed;
    }

    bool InOtherMod() { return otherMod; }

    void NoteLink(bool pressed) { linkPressed = linkPressed || pressed; }

    bool Route(bool back) {
        ImGuiContext& g = *GImGui;
        auto& s = Current();
        ImGuiWindow* nav = g.NavWindow;
        if (s.frame != g.FrameCount || !s.body || !nav || nav->RootWindow != s.body->RootWindow || g.NavLayer != ImGuiNavLayer_Main ||
            g.NavInputSource != ImGuiInputSource_Gamepad || !g.NavCursorVisible || g.ActiveId)
            return false;
        const bool move = g.NavMoveSubmitted && !g.NavInitRequestFromMove &&
                          !(g.NavMoveFlags & (ImGuiNavMoveFlags_IsTabbing | ImGuiNavMoveFlags_FocusApi));
        const ImGuiNavItemData* hit = move ? MoveHit() : nullptr;
        if (Inside(nav, s.sidebar)) {
            if (move && g.NavMoveDir == ImGuiDir_Right && !(hit && Inside(hit->Window, s.sidebar)) && EnterBody(s))
                ImGui::NavMoveRequestCancel();
            if (move && g.NavMoveDir == ImGuiDir_Up && !(hit && Inside(hit->Window, s.sidebar))) {
                ImGui::NavMoveRequestCancel();
                FocusSearch(s);
            }
            return false;
        }
        const ImRect navRect = ImGui::WindowRectRelToAbs(nav, nav->NavRectRel[ImGuiNavLayer_Main]);
        if (!Inside(nav, s.body) && !s.body->Rect().Contains(navRect.GetCenter())) return false;
        if (Inside(nav, s.body)) s.lastBodyWindow = nav->ID;

        if (back) return FocusSelected(s);

        if (move) {
            if (hit && Inside(hit->Window, s.body)) return false;
            const ImGuiDir dir = g.NavMoveDir;
            if (dir == ImGuiDir_Left) {
                ImGui::NavMoveRequestCancel();
                FocusSelected(s);
                return false;
            }
            if (dir != ImGuiDir_Up && dir != ImGuiDir_Down) return false;
            // Up/Down leave the body only for Up to the search box; at the edge of a page child they continue from
            // that child's frame.
            ImGuiWindow* child = nav->RootWindowForNav;
            if (child == s.body->RootWindowForNav || !Inside(child, s.body) || g.NavMoveForwardToNextFrame) {
                const bool toSearch = dir == ImGuiDir_Up && !g.NavMoveForwardToNextFrame;
                ImGui::NavMoveRequestCancel();
                if (toSearch) FocusSearch(s);
                return false;
            }
            const ImGuiNavMoveFlags flags = g.NavMoveFlags & ~ImGuiNavMoveFlags_Forwarded;
            const ImGuiScrollFlags scroll = g.NavMoveScrollFlags;
            ImGuiWindow* parent = child->ParentWindow;
            ImGui::FocusWindow(parent);
            ImGui::SetNavID(child->ChildId, ImGuiNavLayer_Main, 0, ImGui::WindowRectAbsToRel(parent, child->Rect()));
            ImGui::NavMoveRequestForward(dir, dir, flags, scroll);
            return false;
        }
        EnterChildUnderNav(s);
        return false;
    }
}
