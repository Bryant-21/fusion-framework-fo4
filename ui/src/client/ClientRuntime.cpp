#include "client/ClientRuntime.h"
#include "client/DrawDataPolicy.h"
#include "client/PadKeyboardView.h"
#include "fusionui/fo76/Style.h"
#include "fusionui/fo76/Theme.h"
#include "fusionui/Icons.h"
#include "fusionui/Crosshairs.h"
#include "fusionui/Paths.h"
#include "fusionui/modern/SkinWidgets.h"
#include "fusionui/modern/Theme.h"
#include "kit/PadArt.h"

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_internal.h>

#include <algorithm>
#include <atomic>
#include <utility>
#include <cstddef>

namespace fusionui::common {
    void WarmShaders(ID3D11Device* device);
    bool RenderCrtHud(ID3D11Device* device, ID3D11DeviceContext* context, ImDrawData* drawData);
}

namespace fusionui {
    namespace {
        // Clients draw one at a time on the render thread; Render reads it right after its client's Draw.
        thread_local bool backCancelsAsked{}, hudDrawn{};
        std::atomic<bool> hudCrt{};
    }

    void PadKeyboardBackCancels() { backCancelsAsked = true; }
    void SetHudCrt(bool on) { hudCrt = on; }
    void DrawsHud() { hudDrawn = true; }
}

namespace fusionui::client {
    ClientRuntime::ClientRuntime(Client& client, std::string name, bool padPointer, bool scaleWithResolution, bool settings,
                                 std::string settingsVersion, std::string settingsLabel, void (*settingsReset)())
        : client_(client), name_(std::move(name)), scaleWithResolution_(scaleWithResolution), settings_(settings),
          settingsHost_(std::move(settingsVersion), std::move(settingsLabel), settingsReset), pointer_(padPointer) {}

    ClientRuntime::~ClientRuntime() {
        if (!context_) return;
        auto* previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(context_);
        if (backend_) ImGui_ImplDX11_Shutdown();
        ImGui::DestroyContext(context_);
        ImGui::SetCurrentContext(previous == context_ ? nullptr : previous);
    }

    FrameContext ClientRuntime::Context(const FUSIONUI_Frame& f) const {
        return {f.displayWidth, f.displayHeight, f.deltaSeconds, f.cursorX, f.cursorY,
                static_cast<Device>(f.activeDevice), f.focused != 0, f.device, f.context,
                sticks_.lx, sticks_.ly, sticks_.rx, sticks_.ry};
    }

    void ClientRuntime::Render(const FUSIONUI_Frame& frame) {
        if (!frame.device || !frame.context || frame.displayWidth <= 0 || frame.displayHeight <= 0) return;
        auto* previous = ImGui::GetCurrentContext();
        if (!context_) {
            context_ = ImGui::CreateContext();
            ImGui::SetCurrentContext(context_);
            common::RefreshMonitorDpi();
            fo76::InitContext(AssetDir() / "fonts");
        }
        ImGui::SetCurrentContext(context_);
        if (device_ != frame.device) {
            if (backend_) ImGui_ImplDX11_Shutdown();
            backend_ = ImGui_ImplDX11_Init(frame.device, frame.context);
            device_ = frame.device;
            if (backend_) common::WarmShaders(frame.device);
        }
        if (!backend_) { ImGui::SetCurrentContext(previous); return; }
        auto& io = ImGui::GetIO();
        io.DisplaySize = {frame.displayWidth, frame.displayHeight};
        common::SetUiScale(scaleWithResolution_ ? common::ResolveUiScale(frame.displayHeight) : 1.0F);
        common::SetActiveDevice(static_cast<std::uint32_t>(PromptDevice(static_cast<Device>(frame.activeDevice))));
        if (frame.size >= offsetof(FUSIONUI_Frame, hudColor) + sizeof(frame.hudColor) && (frame.hudColor >> 24) != 0) {
            const auto c = frame.hudColor;
            common::SetHudColor(IM_COL32(c >> 16 & 0xFF, c >> 8 & 0xFF, c & 0xFF, 255));
        }
        uicolors::Refresh();
        if (const ImU32 picked = uicolors::Picked(uicolors::Role::Main)) common::SetHudColor(picked);
        ImGui::GetStyle().MouseCursorScale = std::max(1.0F, frame.displayHeight / 720.0F);
        io.DeltaTime = frame.deltaSeconds > 0.0F ? frame.deltaSeconds : 1.0F / 60.0F;
        // The host drops input queued for a closing client, so key-ups never arrive; without this a key
        // held at close stays down and ImGui's key repeat fires it again on reopen.
        if (resetInput_.exchange(false)) {
            io.ClearEventsQueue();
            io.ClearInputKeys();
            io.ClearInputMouse();
            sticks_ = {};
            pointer_.Reset();
            keyboard_ = {};
            settingsHost_.Reset();
        }
        const auto& pad = common::PadTuning();
        // A text field the controller is typing into gets the on-screen keyboard, which takes the pad
        // input (io.WantTextInput is last frame's; the field is still active until Enter lands).
        const bool typing = io.WantTextInput && frame.activeDevice == FUSIONUI_DEVICE_GAMEPAD;
        keyboardEvents_.assign(frame.events, frame.events + frame.eventCount);
        keyboard_.Process(typing, keyboardEvents_, typing && backCancels_);
        auto padFrame = frame;
        padFrame.events = keyboardEvents_.data();
        padFrame.eventCount = static_cast<std::uint32_t>(keyboardEvents_.size());
        const auto pointer = pointer_.Process(padFrame, {pad.deadzone, pad.cursorSpeed, pad.panSpeed, pad.exponent, common::PointerMultiplier()}, events_);
        if (pointer.moved) fusionui::SetCursor(pointer.x, pointer.y);
        auto input = frame;
        input.events = events_.data();
        input.eventCount = static_cast<std::uint32_t>(events_.size());
        input.cursorX = pointer.x;
        input.cursorY = pointer.y;
        // The game cursor is not a usable pointer under our UI, so FusionUI always draws its own.
        // Free-cursor views (map canvas) set MouseDrawCursor = true for gamepad inside their frame.
        io.MouseDrawCursor = (frame.flags & FUSIONUI_FRAME_DRAW_CURSOR) != 0 &&
                             (frame.activeDevice == FUSIONUI_DEVICE_KEYBOARD_MOUSE || pointer.active);
        ApplyEvents(io, input, sticks_);
        const auto ctx = Context(input);
        if (!created_) {
            created_ = true;
            client_.OnContextCreated(ctx);
            modern::theme::LoadFonts(AssetDir() / "fonts");
            icons::Load(ctx.d3d);
        }
        crosshairs::Load(ctx.d3d);
        common::padart::Load(ctx.d3d);
        ImGui_ImplDX11_NewFrame();
        ImGui::NewFrame();
        hudDrawn = false;
        // The skin state is one per module: a client that threw mid-draw would leave its skin on for the next.
        modern::w::skin::End();
        const bool familyControlled = client_.PrepareAppearance();
        if (settings_ && !familyControlled) modern::theme::SetAppearanceClient("FUSIONUI_Settings");
        if (settings_) settingsHost_.Draw(client_, ctx, familyControlled);
        else client_.Draw(ctx);
        claim_ = common::TakePointerClaim();
        backCancels_ = std::exchange(backCancelsAsked, false);
        if (GImGui->PlatformImeData.WantTextInput && frame.activeDevice == FUSIONUI_DEVICE_GAMEPAD)
            DrawPadKeyboard(keyboard_, common::UiScale());
        if (io.MouseDrawCursor && ImGui::IsMousePosValid()) {
            auto* list = ImGui::GetForegroundDrawList();
            const float scale = ImGui::GetStyle().MouseCursorScale;
            const ImU32 ink = fo76::theme::MenuInk();
            icons::Load(ctx.d3d);
            if (ImGui::GetMouseCursor() == ImGuiMouseCursor_Arrow) {
                io.MouseDrawCursor = false;
                common::DrawGameCursor(list, io.MousePos, ink, scale);
            } else if (common::DrawShapeCursor(list, ImGui::GetMouseCursor(), io.MousePos, ink, scale))
                io.MouseDrawCursor = false;
        }
        ImGui::Render();
        if (hudDrawn && (frame.flags & FUSIONUI_FRAME_HIDE_HUD) != 0) DropDrawing(ImGui::GetDrawData());
        if (auto* drawData = ImGui::GetDrawData(); NeedsRenderDrawData(drawData))
            if (!hudDrawn || !hudCrt || !common::RenderCrtHud(frame.device, frame.context, drawData)) ImGui_ImplDX11_RenderDrawData(drawData);
        ImGui::SetCurrentContext(previous);
    }

    void ClientRuntime::DeviceLost() {
        if (!context_) return;
        auto* previous = ImGui::GetCurrentContext();
        ImGui::SetCurrentContext(context_);
        if (backend_) ImGui_ImplDX11_Shutdown();
        common::ReleaseDeviceObjects();
        icons::ReleaseDeviceObjects();
        crosshairs::ReleaseDeviceObjects();
        common::padart::ReleaseDeviceObjects();
        SettingsHost::ReleaseDeviceObjects();
        backend_ = false;
        device_ = nullptr;
        created_ = false;
        client_.OnDeviceLost();
        ImGui::SetCurrentContext(previous);
    }

    void ClientRuntime::FocusChanged(bool focused) {
        if (!focused) resetInput_ = true;
        else {
            common::RefreshPointerMultiplier();
            common::RefreshCursorScale();
            common::RefreshMonitorDpi();
        }
        client_.OnFocusChanged(focused);
    }
}
