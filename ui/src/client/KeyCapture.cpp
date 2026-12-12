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

    bool StepChordCapture(KeyCapture& state, keys::Chord& chord, ImGuiID owner) {
        if (state == KeyCapture::Idle) return false;
        // Every key, so an arrow or Tab being bound does not also move the selection.
        bool held = ImGui::IsMouseDown(0);
        for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
            const auto named = static_cast<ImGuiKey>(key);
            if (ImGui::IsMouseKey(named)) continue;
            const bool stick = named >= ImGuiKey_GamepadLStickLeft && named <= ImGuiKey_GamepadRStickDown;
            held = held || (!stick && ImGui::IsKeyDown(named));
            ImGui::SetKeyOwner(named, owner);
        }
        if (state == KeyCapture::Waiting) {
            if (!held) state = KeyCapture::Armed;
            return false;
        }
        const auto pressed = [](ImGuiKey key) { return ImGui::IsKeyPressed(key, false); };
        if (pressed(ImGuiKey_Escape) || pressed(ImGuiKey_GamepadFaceRight) || ImGui::IsMouseClicked(0)) {
            state = KeyCapture::Idle;
            return false;
        }
        const auto& io = ImGui::GetIO();
        const int modifiers = (io.KeyShift ? 1 : 0) | (io.KeyCtrl ? 2 : 0) | (io.KeyAlt ? 4 : 0);
        int code{};
        for (int vk = 8; vk < 255 && !code; ++vk) {
            const bool modifier = (vk >= VK_SHIFT && vk <= VK_MENU) || vk == VK_LWIN || vk == VK_RWIN || (vk >= VK_LSHIFT && vk <= VK_RMENU);
            const auto key = KeyFromVk(static_cast<std::uint32_t>(vk));
            if (!modifier && key != ImGuiKey_None && pressed(key)) code = vk;
        }
        for (int button = 1; button < 5 && !code; ++button) if (ImGui::IsMouseClicked(button)) code = 256 + button;
        // MCM's gamepad order, from 266.
        static constexpr ImGuiKey pad[]{ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
            ImGuiKey_GamepadStart, ImGuiKey_GamepadBack, ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1,
            ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2};
        for (int i = 0; i < IM_ARRAYSIZE(pad) && !code; ++i) if (pressed(pad[i])) code = 266 + i;
        if (!code) return false;
        state = KeyCapture::Idle;
        chord = code == VK_BACK && !modifiers ? keys::Chord{} : keys::Chord{code, modifiers};
        return true;
    }
}
