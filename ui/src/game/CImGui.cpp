// The ImGui half of F4SE Menu Framework's interface (MenuFramework.cpp is the other): its mods call ImGui 1.90.8 by C name.
#include <Windows.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cfloat>
#include <cstdarg>
#include <cstddef>

#define API(type) extern "C" type
#define STUB(name)                                              \
    extern "C" void* name() {                                   \
        static std::atomic_flag told;                           \
        if (!told.test_and_set()) Unsupported(#name);           \
        return nullptr;                                         \
    }

namespace {
    void Unsupported(const char* name) { spdlog::warn("F4SE Menu Framework mods: {} does nothing here", name); }

    template <class Fn>
    struct Finally {
        Fn run;
        ~Finally() { run(); }
    };
    template <class Fn>
    Finally(Fn) -> Finally<Fn>;

    ImTextureRef Texture(void* srv) { return ImTextureRef(static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(srv))); }

    struct Bit { int old, now; };
    template <std::size_t N>
    int Moved(int flags, const Bit (&moves)[N]) {
        int cleared = flags, result{};
        for (const auto& [old, now] : moves) {
            if (flags & old) result |= now;
            cleared &= ~old;
        }
        return cleared | result;
    }

    int OldInputTextFlags(int flags) {
        static constexpr Bit moves[]{{1 << 2, ImGuiInputTextFlags_CharsUppercase}, {1 << 3, ImGuiInputTextFlags_CharsNoBlank},
            {1 << 4, ImGuiInputTextFlags_AutoSelectAll}, {1 << 5, ImGuiInputTextFlags_EnterReturnsTrue},
            {1 << 6, ImGuiInputTextFlags_CallbackCompletion}, {1 << 7, ImGuiInputTextFlags_CallbackHistory},
            {1 << 8, ImGuiInputTextFlags_CallbackAlways}, {1 << 9, ImGuiInputTextFlags_CallbackCharFilter},
            {1 << 10, ImGuiInputTextFlags_AllowTabInput}, {1 << 11, ImGuiInputTextFlags_CtrlEnterForNewLine},
            {1 << 12, ImGuiInputTextFlags_NoHorizontalScroll}, {1 << 13, ImGuiInputTextFlags_AlwaysOverwrite},
            {1 << 14, ImGuiInputTextFlags_ReadOnly}, {1 << 15, ImGuiInputTextFlags_Password},
            {1 << 16, ImGuiInputTextFlags_NoUndoRedo}, {1 << 17, ImGuiInputTextFlags_CharsScientific},
            {1 << 18, ImGuiInputTextFlags_CallbackResize}, {1 << 19, ImGuiInputTextFlags_CallbackEdit},
            {1 << 20, ImGuiInputTextFlags_EscapeClearsAll}};
        return Moved(flags & 0x1FFFFF, moves);
    }
    int OldSliderFlags(int flags) {
        static constexpr Bit moves[]{{1 << 4, ImGuiSliderFlags_AlwaysClamp}};
        return Moved(flags & 0xF0, moves);
    }
    int OldColorEditFlags(int flags) {
        static constexpr Bit moves[]{{1 << 16, ImGuiColorEditFlags_AlphaBar}, {1 << 17, 0}, {1 << 18, ImGuiColorEditFlags_AlphaPreviewHalf}};
        return Moved(flags, moves);
    }
    int OldTabBarFlags(int flags) {
        static constexpr Bit moves[]{{1 << 6, ImGuiTabBarFlags_FittingPolicyShrink}, {1 << 7, ImGuiTabBarFlags_FittingPolicyScroll}};
        return Moved(flags, moves);
    }
    int OldTreeNodeFlags(int flags) {
        static constexpr Bit moves[]{{1 << 13, ImGuiTreeNodeFlags_SpanLabelWidth}, {1 << 14, ImGuiTreeNodeFlags_SpanAllColumns},
            {1 << 15, ImGuiTreeNodeFlags_NavLeftJumpsToParent}};
        return Moved(flags, moves);
    }
    int OldPopupFlags(int flags) {
        static constexpr int buttons[]{ImGuiPopupFlags_MouseButtonLeft, ImGuiPopupFlags_MouseButtonRight, ImGuiPopupFlags_MouseButtonMiddle, 0};
        return (flags & ~0x1F) | buttons[flags & 3];
    }
    // The bits above are docking's or ImGui's own.
    int OldWindowFlags(int flags) { return flags & ((1 << 19) - 1); }
    int OldInputFlags(int flags) { return flags & ImGuiInputFlags_Repeat; }
    ImGuiKey OldKey(int key) {
        const int pad = ImGuiKey_GamepadStart - 1;  // ImGuiKey_Oem102 was added before it
        return static_cast<ImGuiKey>(key >= pad && key < (1 << 12) ? key + 1 : key);
    }
    int OldKeyChord(int chord) {
        const int shortcut = chord & (1 << 11) ? static_cast<int>(ImGuiMod_Ctrl) : 0;
        return (chord & ImGuiMod_Mask_) | shortcut | OldKey(chord & ~ImGuiMod_Mask_ & ~(1 << 11));
    }
    int OldMouseCursor(int cursor) { return cursor == 8 ? ImGuiMouseCursor_NotAllowed : cursor; }

    // Docking's two colours have no twin here.
    constexpr int kOldColors = 55;
    int OldCol(int color) {
        static constexpr std::array late{ImGuiCol_Tab, ImGuiCol_TabHovered, ImGuiCol_TabSelected, ImGuiCol_TabDimmed, ImGuiCol_TabDimmedSelected,
            ImGuiCol_HeaderActive, ImGuiCol_WindowBg, ImGuiCol_PlotLines, ImGuiCol_PlotLinesHovered, ImGuiCol_PlotHistogram,
            ImGuiCol_PlotHistogramHovered, ImGuiCol_TableHeaderBg, ImGuiCol_TableBorderStrong, ImGuiCol_TableBorderLight, ImGuiCol_TableRowBg,
            ImGuiCol_TableRowBgAlt, ImGuiCol_TextSelectedBg, ImGuiCol_DragDropTarget, ImGuiCol_NavCursor, ImGuiCol_NavWindowingHighlight,
            ImGuiCol_NavWindowingDimBg, ImGuiCol_ModalWindowDimBg};
        constexpr int first = ImGuiCol_ResizeGripActive + 1;
        static_assert(first == 33 && first + late.size() == kOldColors);
        if (color < 0 || color >= kOldColors) return ImGuiCol_Text;
        return color < first ? color : late[static_cast<std::size_t>(color - first)];
    }
    int OldStyleVar(int var) {
        static constexpr std::array late{ImGuiStyleVar_GrabMinSize, ImGuiStyleVar_GrabRounding, ImGuiStyleVar_TabRounding, ImGuiStyleVar_TabBorderSize,
            ImGuiStyleVar_TabBarBorderSize, ImGuiStyleVar_TableAngledHeadersAngle, ImGuiStyleVar_TableAngledHeadersTextAlign,
            ImGuiStyleVar_ButtonTextAlign, ImGuiStyleVar_SelectableTextAlign, ImGuiStyleVar_SeparatorTextBorderSize,
            ImGuiStyleVar_SeparatorTextAlign, ImGuiStyleVar_SeparatorTextPadding};
        constexpr int first = ImGuiStyleVar_ScrollbarRounding + 1;
        static_assert(first == 20);
        if (var < first) return var;
        const auto index = static_cast<std::size_t>(var - first);
        return index < late.size() ? late[index] : ImGuiStyleVar_TabBarBorderSize;
    }

    // What these mods read through the pointers igGetIO and igGetStyle return; writing to them changes nothing.
    struct OldIO {
        int configFlags, backendFlags;
        ImVec2 displaySize;
        float deltaTime, iniSavingRate;
        const char *iniFilename, *logFilename;
        void* userData;
        ImFontAtlas* fonts;
        float fontGlobalScale;
        bool fontAllowUserScaling;
        ImFont* fontDefault;
        ImVec2 framebufferScale;
        // Zeroed, like the rest: not filled in.
        std::byte settings[0x84];
        float framerate;
        int metrics[4];
        ImVec2 mouseDelta;
        void* context;
        ImVec2 mousePos;
        bool mouseDown[5];
        float mouseWheel, mouseWheelH;
        std::byte rest[0x8000];
    };
    static_assert(offsetof(OldIO, framerate) == 0xD4 && offsetof(OldIO, mousePos) == 0xF8 && offsetof(OldIO, mouseWheel) == 0x108);
    struct OldViewport {
        ImGuiID id;
        int flags;
        ImVec2 pos, size, workPos, workSize;
        std::byte rest[0x100];
    };
    struct OldStyle {
        float alpha, disabledAlpha;
        ImVec2 windowPadding;
        float windowRounding, windowBorderSize;
        ImVec2 windowMinSize, windowTitleAlign;
        int windowMenuButtonPosition;
        float childRounding, childBorderSize, popupRounding, popupBorderSize;
        ImVec2 framePadding;
        float frameRounding, frameBorderSize;
        ImVec2 itemSpacing, itemInnerSpacing, cellPadding, touchExtraPadding;
        float indentSpacing, columnsMinSpacing, scrollbarSize, scrollbarRounding, grabMinSize, grabRounding, logSliderDeadzone;
        float tabRounding, tabBorderSize, tabMinWidthForCloseButton, tabBarBorderSize, tableAngledHeadersAngle;
        ImVec2 tableAngledHeadersTextAlign;
        int colorButtonPosition;
        ImVec2 buttonTextAlign, selectableTextAlign;
        float separatorTextBorderSize;
        ImVec2 separatorTextAlign, separatorTextPadding, displayWindowPadding, displaySafeAreaPadding;
        float dockingSeparatorSize, mouseCursorScale;
        bool antiAliasedLines, antiAliasedLinesUseTex, antiAliasedFill;
        float curveTessellationTol, circleTessellationMaxError;
        ImVec4 colors[kOldColors];
        std::byte rest[0x400];
    };

}

API(OldIO*) igGetIO() {
    static OldIO old;
    const auto& io = ImGui::GetIO();
    old.configFlags = io.ConfigFlags;
    old.backendFlags = io.BackendFlags;
    old.displaySize = io.DisplaySize;
    old.deltaTime = io.DeltaTime;
    old.fonts = io.Fonts;
    old.fontGlobalScale = 1.0F;
    old.fontDefault = io.FontDefault;
    old.framebufferScale = io.DisplayFramebufferScale;
    old.framerate = io.Framerate;
    old.mouseDelta = io.MouseDelta;
    old.mousePos = io.MousePos;
    std::ranges::copy(io.MouseDown, old.mouseDown);
    old.mouseWheel = io.MouseWheel;
    old.mouseWheelH = io.MouseWheelH;
    return &old;
}
API(OldStyle*) igGetStyle() {
    static OldStyle old;
    const auto& s = ImGui::GetStyle();
    old.alpha = s.Alpha; old.disabledAlpha = s.DisabledAlpha;
    old.windowPadding = s.WindowPadding; old.windowRounding = s.WindowRounding; old.windowBorderSize = s.WindowBorderSize;
    old.windowMinSize = s.WindowMinSize; old.windowTitleAlign = s.WindowTitleAlign; old.windowMenuButtonPosition = s.WindowMenuButtonPosition;
    old.childRounding = s.ChildRounding; old.childBorderSize = s.ChildBorderSize;
    old.popupRounding = s.PopupRounding; old.popupBorderSize = s.PopupBorderSize;
    old.framePadding = s.FramePadding; old.frameRounding = s.FrameRounding; old.frameBorderSize = s.FrameBorderSize;
    old.itemSpacing = s.ItemSpacing; old.itemInnerSpacing = s.ItemInnerSpacing; old.cellPadding = s.CellPadding;
    old.touchExtraPadding = s.TouchExtraPadding; old.indentSpacing = s.IndentSpacing; old.columnsMinSpacing = s.ColumnsMinSpacing;
    old.scrollbarSize = s.ScrollbarSize; old.scrollbarRounding = s.ScrollbarRounding;
    old.grabMinSize = s.GrabMinSize; old.grabRounding = s.GrabRounding; old.logSliderDeadzone = s.LogSliderDeadzone;
    old.tabRounding = s.TabRounding; old.tabBorderSize = s.TabBorderSize; old.tabBarBorderSize = s.TabBarBorderSize;
    old.tableAngledHeadersAngle = s.TableAngledHeadersAngle; old.tableAngledHeadersTextAlign = s.TableAngledHeadersTextAlign;
    old.colorButtonPosition = s.ColorButtonPosition; old.buttonTextAlign = s.ButtonTextAlign; old.selectableTextAlign = s.SelectableTextAlign;
    old.separatorTextBorderSize = s.SeparatorTextBorderSize; old.separatorTextAlign = s.SeparatorTextAlign;
    old.separatorTextPadding = s.SeparatorTextPadding; old.displayWindowPadding = s.DisplayWindowPadding;
    old.displaySafeAreaPadding = s.DisplaySafeAreaPadding; old.mouseCursorScale = s.MouseCursorScale;
    old.antiAliasedLines = s.AntiAliasedLines; old.antiAliasedLinesUseTex = s.AntiAliasedLinesUseTex; old.antiAliasedFill = s.AntiAliasedFill;
    old.curveTessellationTol = s.CurveTessellationTol; old.circleTessellationMaxError = s.CircleTessellationMaxError;
    for (int i = 0; i < kOldColors; ++i) old.colors[i] = s.Colors[OldCol(i)];
    return &old;
}

API(const char*) igGetVersion() { return "1.90.8"; }
API(bool) igDebugCheckVersionAndDataLayout(const char*, size_t, size_t, size_t, size_t, size_t, size_t) { return true; }
API(float) igGET_FLT_MAX() { return FLT_MAX; }
API(float) igGET_FLT_MIN() { return FLT_MIN; }
API(float) igGetWindowDpiScale() { return 1.0F; }
API(OldViewport*) igGetMainViewport() {
    static OldViewport old;
    const auto& now = *ImGui::GetMainViewport();
    old.id = now.ID;
    old.flags = now.Flags;
    old.pos = now.Pos;
    old.size = now.Size;
    old.workPos = now.WorkPos;
    old.workSize = now.WorkSize;
    return &old;
}
API(OldViewport*) igGetWindowViewport() { return igGetMainViewport(); }
API(ImDrawList*) igGetBackgroundDrawList_ViewportPtr(OldViewport*) { return ImGui::GetBackgroundDrawList(); }
API(ImDrawList*) igGetForegroundDrawList_ViewportPtr(OldViewport*) { return ImGui::GetForegroundDrawList(); }
// Size 0 keeps the size in use: a page's text stays at Fusion's.
API(void) igPushFont(ImFont* font) { ImGui::PushFont(font, 0.0F); }
API(void) igSetWindowFontScale(float scale) { ImGui::SetWindowFontScale(scale); }
API(void) igImage(void* texture, ImVec2 size, ImVec2 uv0, ImVec2 uv1, ImVec4 tint, ImVec4) {
    ImGui::ImageWithBg(Texture(texture), size, uv0, uv1, ImVec4(0, 0, 0, 0), tint);
}
API(void) igPushItemFlag(int flag, bool on) {
    // Private flags then; any other pushes nothing, but keeps the stack balanced.
    ImGui::PushItemFlag(flag == 1 ? ImGuiItemFlags_NoTabStop : flag == 2 ? ImGuiItemFlags_ButtonRepeat : flag == 4 ? ImGuiItemFlags_Disabled :
        flag == 8 ? ImGuiItemFlags_NoNav : ImGuiItemFlags_None, on);
}
API(void) igPushButtonRepeat(bool repeat) { ImGui::PushItemFlag(ImGuiItemFlags_ButtonRepeat, repeat); }
API(void) igPopButtonRepeat() { ImGui::PopItemFlag(); }
API(void) igPushTabStop(bool stop) { ImGui::PushItemFlag(ImGuiItemFlags_NoTabStop, !stop); }
API(void) igPopTabStop() { ImGui::PopItemFlag(); }
API(void) igGetWindowContentRegionMin(ImVec2* out) { *out = ImGui::GetCursorStartPos(); }
API(void) igGetContentRegionMax(ImVec2* out) {
    const auto cursor = ImGui::GetCursorPos(), left = ImGui::GetContentRegionAvail();
    *out = ImVec2(cursor.x + left.x, cursor.y + left.y);
}
API(void) igGetWindowContentRegionMax(ImVec2* out) { igGetContentRegionMax(out); }

// Private ones that ordinary pages use, or whose missing push would unbalance a public pop.
API(void) igPushMultiItemsWidths(int count, float width) { ImGui::PushMultiItemsWidths(count, width); }
API(void) igPushOverrideID(ImGuiID id) { ImGui::PushOverrideID(id); }
API(void) igTreePushOverrideID(ImGuiID id) { ImGui::TreePushOverrideID(id); }
API(void) igItemSize_Vec2(ImVec2 size, float baseline) { ImGui::ItemSize(size, baseline); }
API(void) igSeparatorEx(int flags, float thickness) { ImGui::SeparatorEx(flags, thickness); }
API(void) igTextEx(const char* text, const char* end, int) { ImGui::TextUnformatted(text, end); }

API(ImGuiListClipper*) ImGuiListClipper_ImGuiListClipper() { return IM_NEW(ImGuiListClipper)(); }
API(void) ImGuiListClipper_destroy(ImGuiListClipper* self) { IM_DELETE(self); }
API(void) ImGuiListClipper_Begin(ImGuiListClipper* self, int count, float height) { self->Begin(count, height); }
API(void) ImGuiListClipper_End(ImGuiListClipper* self) { self->End(); }
API(bool) ImGuiListClipper_Step(ImGuiListClipper* self) { return self->Step(); }
API(void) ImGuiListClipper_IncludeItemByIndex(ImGuiListClipper* self, int index) { self->IncludeItemByIndex(index); }
API(void) ImGuiListClipper_IncludeItemsByIndex(ImGuiListClipper* self, int begin, int end) { self->IncludeItemsByIndex(begin, end); }

API(ImGuiTextFilter*) ImGuiTextFilter_ImGuiTextFilter(const char* filter) { return IM_NEW(ImGuiTextFilter)(filter ? filter : ""); }
API(void) ImGuiTextFilter_destroy(ImGuiTextFilter* self) { IM_DELETE(self); }
API(bool) ImGuiTextFilter_Draw(ImGuiTextFilter* self, const char* label, float width) { return self->Draw(label, width); }
API(bool) ImGuiTextFilter_PassFilter(ImGuiTextFilter* self, const char* text, const char* end) { return self->PassFilter(text, end); }
API(void) ImGuiTextFilter_Build(ImGuiTextFilter* self) { self->Build(); }
API(void) ImGuiTextFilter_Clear(ImGuiTextFilter* self) { self->Clear(); }
API(bool) ImGuiTextFilter_IsActive(ImGuiTextFilter* self) { return self->IsActive(); }

API(void) ImGuiStorage_Clear(ImGuiStorage* self) { self->Clear(); }
API(int) ImGuiStorage_GetInt(ImGuiStorage* self, ImGuiID key, int fallback) { return self->GetInt(key, fallback); }
API(void) ImGuiStorage_SetInt(ImGuiStorage* self, ImGuiID key, int value) { self->SetInt(key, value); }
API(bool) ImGuiStorage_GetBool(ImGuiStorage* self, ImGuiID key, bool fallback) { return self->GetBool(key, fallback); }
API(void) ImGuiStorage_SetBool(ImGuiStorage* self, ImGuiID key, bool value) { self->SetBool(key, value); }
API(float) ImGuiStorage_GetFloat(ImGuiStorage* self, ImGuiID key, float fallback) { return self->GetFloat(key, fallback); }
API(void) ImGuiStorage_SetFloat(ImGuiStorage* self, ImGuiID key, float value) { self->SetFloat(key, value); }
API(void*) ImGuiStorage_GetVoidPtr(ImGuiStorage* self, ImGuiID key) { return self->GetVoidPtr(key); }
API(void) ImGuiStorage_SetVoidPtr(ImGuiStorage* self, ImGuiID key, void* value) { self->SetVoidPtr(key, value); }

API(void) ImGuiInputTextCallbackData_DeleteChars(ImGuiInputTextCallbackData* self, int pos, int count) { self->DeleteChars(pos, count); }
API(void) ImGuiInputTextCallbackData_InsertChars(ImGuiInputTextCallbackData* self, int pos, const char* text, const char* end) { self->InsertChars(pos, text, end); }
API(bool) ImGuiPayload_IsDataType(const ImGuiPayload* self, const char* type) { return self->IsDataType(type); }
API(bool) ImGuiPayload_IsDelivery(const ImGuiPayload* self) { return self->IsDelivery(); }
API(bool) ImGuiPayload_IsPreview(const ImGuiPayload* self) { return self->IsPreview(); }
API(void) ImGuiViewport_GetCenter(ImVec2* out, const OldViewport* self) { *out = {self->pos.x + self->size.x * 0.5F, self->pos.y + self->size.y * 0.5F}; }
API(void) ImGuiViewport_GetWorkCenter(ImVec2* out, const OldViewport* self) { *out = {self->workPos.x + self->workSize.x * 0.5F, self->workPos.y + self->workSize.y * 0.5F}; }
API(void) ImFont_CalcTextSizeA(ImVec2* out, ImFont* self, float size, float maxWidth, float wrapWidth, const char* text, const char* end, const char** rest) {
    *out = self->CalcTextSizeA(size, maxWidth, wrapWidth, text, end, rest);
}
API(ImVec2*) ImVec2_ImVec2_Nil() { return IM_NEW(ImVec2)(); }
API(ImVec2*) ImVec2_ImVec2_Float(float x, float y) { return IM_NEW(ImVec2)(x, y); }
API(void) ImVec2_destroy(ImVec2* self) { IM_DELETE(self); }
API(ImVec4*) ImVec4_ImVec4_Nil() { return IM_NEW(ImVec4)(); }
API(ImVec4*) ImVec4_ImVec4_Float(float x, float y, float z, float w) { return IM_NEW(ImVec4)(x, y, z, w); }
API(void) ImVec4_destroy(ImVec4* self) { IM_DELETE(self); }
API(ImColor*) ImColor_ImColor_Nil() { return IM_NEW(ImColor)(); }
API(ImColor*) ImColor_ImColor_Float(float r, float g, float b, float a) { return IM_NEW(ImColor)(r, g, b, a); }
API(ImColor*) ImColor_ImColor_Vec4(ImVec4 color) { return IM_NEW(ImColor)(color); }
API(ImColor*) ImColor_ImColor_Int(int r, int g, int b, int a) { return IM_NEW(ImColor)(r, g, b, a); }
API(ImColor*) ImColor_ImColor_U32(ImU32 color) { return IM_NEW(ImColor)(color); }
API(void) ImColor_HSV(ImColor* out, float h, float s, float v, float a) { *out = ImColor::HSV(h, s, v, a); }
API(void) ImColor_destroy(ImColor* self) { IM_DELETE(self); }

#include "game/CImGui.inc"
