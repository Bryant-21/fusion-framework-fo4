#include "client/KeyCapture.h"
#include "client/InputMap.h"

#include <Windows.h>
#include <imgui_internal.h>

#include <initializer_list>

namespace fusionui::client {
    bool StepKeyCapture(KeyCapture& state, int& vk, ImGuiID owner) {
        if (state == KeyCapture::Idle) return false;
        for (const auto key : {ImGuiKey_Escape, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_Space,
                               ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight})
            ImGui::SetKeyOwner(key, owner);
        const auto key = [](int code) { return KeyFromVk(static_cast<std::uint32_t>(code)); };
        if (state == KeyCapture::Waiting) {
            bool held = ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown);
            for (int code = 8; code < 255 && !held; ++code) held = key(code) != ImGuiKey_None && ImGui::IsKeyDown(key(code));
            if (!held) state = KeyCapture::Armed;
            return false;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false)) {
            state = KeyCapture::Idle;
            return false;
        }
        for (int code = 8; code < 255; ++code) {
            if (key(code) == ImGuiKey_None || !ImGui::IsKeyPressed(key(code), false)) continue;
            state = KeyCapture::Idle;
            if (code == VK_ESCAPE) return false;
            vk = code == VK_BACK || code == VK_DELETE ? 0 : code;
            return true;
        }
        return false;
    }
}
