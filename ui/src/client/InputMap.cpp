#include "client/InputMap.h"
#include "core/PadCursor.h"
#include "fusionui/Keybindings.h"

namespace fusionui::client {
    ImGuiKey KeyFromVk(std::uint32_t vk) {
        if (vk >= 'A' && vk <= 'Z') return static_cast<ImGuiKey>(ImGuiKey_A + (vk - 'A'));
        if (vk >= '0' && vk <= '9') return static_cast<ImGuiKey>(ImGuiKey_0 + (vk - '0'));
        if (vk >= 0x70 && vk <= 0x7B) return static_cast<ImGuiKey>(ImGuiKey_F1 + (vk - 0x70));
        if (vk >= 0x7C && vk <= 0x87) return static_cast<ImGuiKey>(ImGuiKey_F13 + (vk - 0x7C));
        if (vk >= 0x60 && vk <= 0x69) return static_cast<ImGuiKey>(ImGuiKey_Keypad0 + (vk - 0x60));
        switch (vk) {
        case 0x08: return ImGuiKey_Backspace;   case 0x09: return ImGuiKey_Tab;
        case 0x0D: return ImGuiKey_Enter;       case 0x1B: return ImGuiKey_Escape;
        case 0x20: return ImGuiKey_Space;       case 0x21: return ImGuiKey_PageUp;
        case 0x22: return ImGuiKey_PageDown;    case 0x23: return ImGuiKey_End;
        case 0x24: return ImGuiKey_Home;        case 0x25: return ImGuiKey_LeftArrow;
        case 0x26: return ImGuiKey_UpArrow;     case 0x27: return ImGuiKey_RightArrow;
        case 0x28: return ImGuiKey_DownArrow;   case 0x2D: return ImGuiKey_Insert;
        case 0x2E: return ImGuiKey_Delete;
        case 0x10: case 0xA0: return ImGuiKey_LeftShift;   case 0xA1: return ImGuiKey_RightShift;
        case 0x11: case 0xA2: return ImGuiKey_LeftCtrl;    case 0xA3: return ImGuiKey_RightCtrl;
        case 0x12: case 0xA4: return ImGuiKey_LeftAlt;     case 0xA5: return ImGuiKey_RightAlt;
        case 0x5B: return ImGuiKey_LeftSuper;              case 0x5C: return ImGuiKey_RightSuper;
        case 0xBA: return ImGuiKey_Semicolon;   case 0xBB: return ImGuiKey_Equal;
        case 0xBC: return ImGuiKey_Comma;       case 0xBD: return ImGuiKey_Minus;
        case 0xBE: return ImGuiKey_Period;      case 0xBF: return ImGuiKey_Slash;
        case 0xC0: return ImGuiKey_GraveAccent; case 0xDB: return ImGuiKey_LeftBracket;
        case 0xDC: return ImGuiKey_Backslash;   case 0xDD: return ImGuiKey_RightBracket;
        case 0xDE: return ImGuiKey_Apostrophe;
        case 0x13: return ImGuiKey_Pause;       case 0x14: return ImGuiKey_CapsLock;
        case 0x2C: return ImGuiKey_PrintScreen; case 0x5D: return ImGuiKey_Menu;
        case 0x90: return ImGuiKey_NumLock;     case 0x91: return ImGuiKey_ScrollLock;
        case 0x6A: return ImGuiKey_KeypadMultiply; case 0x6E: return ImGuiKey_KeypadDecimal;
        case 0x6F: return ImGuiKey_KeypadDivide;
        case 0x6B: return ImGuiKey_KeypadAdd;   case 0x6D: return ImGuiKey_KeypadSubtract;
        default: return ImGuiKey_None;
        }
    }

    ImGuiKey KeyFromPad(std::uint32_t padButton) {
        switch (padButton) {
        case FUSIONUI_PAD_A: return ImGuiKey_GamepadFaceDown;
        case FUSIONUI_PAD_B: return ImGuiKey_GamepadFaceRight;
        case FUSIONUI_PAD_X: return ImGuiKey_GamepadFaceLeft;
        case FUSIONUI_PAD_Y: return ImGuiKey_GamepadFaceUp;
        case FUSIONUI_PAD_LB: return ImGuiKey_GamepadL1;
        case FUSIONUI_PAD_RB: return ImGuiKey_GamepadR1;
        case FUSIONUI_PAD_LT: return ImGuiKey_GamepadL2;
        case FUSIONUI_PAD_RT: return ImGuiKey_GamepadR2;
        case FUSIONUI_PAD_BACK: return ImGuiKey_GamepadBack;
        case FUSIONUI_PAD_START: return ImGuiKey_GamepadStart;
        case FUSIONUI_PAD_LS: return ImGuiKey_GamepadL3;
        case FUSIONUI_PAD_RS: return ImGuiKey_GamepadR3;
        case FUSIONUI_PAD_DPAD_UP: return ImGuiKey_GamepadDpadUp;
        case FUSIONUI_PAD_DPAD_DOWN: return ImGuiKey_GamepadDpadDown;
        case FUSIONUI_PAD_DPAD_LEFT: return ImGuiKey_GamepadDpadLeft;
        case FUSIONUI_PAD_DPAD_RIGHT: return ImGuiKey_GamepadDpadRight;
        default: return ImGuiKey_None;
        }
    }

    ImGuiKey KeyFromHotkey(int code) {
        // MCM's gamepad order, from 266.
        static constexpr ImGuiKey pad[]{ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight,
            ImGuiKey_GamepadStart, ImGuiKey_GamepadBack, ImGuiKey_GamepadL3, ImGuiKey_GamepadR3, ImGuiKey_GamepadL1, ImGuiKey_GamepadR1,
            ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft, ImGuiKey_GamepadFaceUp, ImGuiKey_GamepadL2, ImGuiKey_GamepadR2};
        if (code > 0 && code < 256) return KeyFromVk(static_cast<std::uint32_t>(code));
        if (code >= 256 && code < 256 + ImGuiMouseButton_COUNT) return static_cast<ImGuiKey>(ImGuiKey_MouseLeft + (code - 256));
        if (code >= 266 && code < 266 + IM_ARRAYSIZE(pad)) return pad[code - 266];
        return ImGuiKey_None;
    }

    bool HotkeyHeld(int code, int modifiers, bool pressed, bool repeat) {
        const auto key = KeyFromHotkey(code);
        if (key == ImGuiKey_None || !(pressed ? ImGui::IsKeyPressed(key, repeat) : ImGui::IsKeyDown(key))) return false;
        // A pad button ignores the keyboard's modifiers; a controller chord's first button must be down.
        if (code >= 266) return !keys::HeldPadButton(modifiers) || ImGui::IsKeyDown(KeyFromHotkey(keys::HeldPadButton(modifiers)));
        const auto& io = ImGui::GetIO();
        return modifiers == ((io.KeyShift ? 1 : 0) | (io.KeyCtrl ? 2 : 0) | (io.KeyAlt ? 4 : 0));
    }

    namespace {
        void SetModBit(ImGuiIO& io, std::uint8_t& mask, std::uint8_t bit, bool down, ImGuiKey mod) {
            if (down) mask = static_cast<std::uint8_t>(mask | bit);
            else mask = static_cast<std::uint8_t>(mask & ~bit);
            io.AddKeyEvent(mod, mask != 0);
        }

        void UpdateMod(ImGuiIO& io, std::uint32_t vk, bool down, StickState& sticks) {
            switch (vk) {
            case 0x11: SetModBit(io, sticks.ctrlMask, 1u, down, ImGuiMod_Ctrl); break;
            case 0xA2: SetModBit(io, sticks.ctrlMask, 2u, down, ImGuiMod_Ctrl); break;
            case 0xA3: SetModBit(io, sticks.ctrlMask, 4u, down, ImGuiMod_Ctrl); break;
            case 0x10: SetModBit(io, sticks.shiftMask, 1u, down, ImGuiMod_Shift); break;
            case 0xA0: SetModBit(io, sticks.shiftMask, 2u, down, ImGuiMod_Shift); break;
            case 0xA1: SetModBit(io, sticks.shiftMask, 4u, down, ImGuiMod_Shift); break;
            case 0x12: SetModBit(io, sticks.altMask, 1u, down, ImGuiMod_Alt); break;
            case 0xA4: SetModBit(io, sticks.altMask, 2u, down, ImGuiMod_Alt); break;
            case 0xA5: SetModBit(io, sticks.altMask, 4u, down, ImGuiMod_Alt); break;
            case 0x5B: SetModBit(io, sticks.superMask, 1u, down, ImGuiMod_Super); break;
            case 0x5C: SetModBit(io, sticks.superMask, 2u, down, ImGuiMod_Super); break;
            default: break;
            }
        }

        void Stick(ImGuiIO& io, float x, float y, float deadzone, ImGuiKey left, ImGuiKey right, ImGuiKey up, ImGuiKey down) {
            x = core::Deadzone(x, deadzone);
            y = core::Deadzone(y, deadzone);
            io.AddKeyAnalogEvent(left, x < 0.0F, x < 0.0F ? -x : 0.0F);
            io.AddKeyAnalogEvent(right, x > 0.0F, x > 0.0F ? x : 0.0F);
            io.AddKeyAnalogEvent(up, y > 0.0F, y > 0.0F ? y : 0.0F);
            io.AddKeyAnalogEvent(down, y < 0.0F, y < 0.0F ? -y : 0.0F);
        }
    }

    void ApplyEvents(ImGuiIO& io, const FUSIONUI_Frame& frame, StickState& sticks, float deadzone) {
        io.AddMousePosEvent(frame.cursorX, frame.cursorY);
        for (std::uint32_t i = 0; i < frame.eventCount; ++i) {
            const auto& e = frame.events[i];
            switch (e.type) {
            case FUSIONUI_EV_MOUSE_BUTTON:
                if (e.code < ImGuiMouseButton_COUNT) io.AddMouseButtonEvent(static_cast<int>(e.code), e.down != 0);
                break;
            case FUSIONUI_EV_MOUSE_WHEEL: io.AddMouseWheelEvent(0.0F, e.y); break;
            case FUSIONUI_EV_KEY: {
                const bool down = e.down != 0;
                UpdateMod(io, e.code, down, sticks);
                if (const auto key = KeyFromVk(e.code); key != ImGuiKey_None) io.AddKeyEvent(key, down);
                break;
            }
            case FUSIONUI_EV_CHAR: io.AddInputCharacterUTF16(static_cast<ImWchar16>(e.code)); break;
            case FUSIONUI_EV_PAD_BUTTON:
                if (const auto key = KeyFromPad(e.code); key != ImGuiKey_None)
                    io.AddKeyAnalogEvent(key, e.down != 0, e.down != 0 ? (e.x > 0.0F ? e.x : 1.0F) : 0.0F);
                break;
            case FUSIONUI_EV_PAD_STICK:
                if (e.code == FUSIONUI_STICK_LEFT) {
                    sticks.lx = e.x; sticks.ly = e.y;
                    Stick(io, e.x, e.y, deadzone, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight,
                          ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown);
                } else {
                    sticks.rx = e.x; sticks.ry = e.y;
                    Stick(io, e.x, e.y, deadzone, ImGuiKey_GamepadRStickLeft, ImGuiKey_GamepadRStickRight,
                          ImGuiKey_GamepadRStickUp, ImGuiKey_GamepadRStickDown);
                }
                break;
            case FUSIONUI_EV_FOCUS:
                if (e.down == 0) {
                    sticks.ctrlMask = sticks.shiftMask = sticks.altMask = sticks.superMask = 0;
                    io.AddKeyEvent(ImGuiMod_Ctrl, false);
                    io.AddKeyEvent(ImGuiMod_Shift, false);
                    io.AddKeyEvent(ImGuiMod_Alt, false);
                    io.AddKeyEvent(ImGuiMod_Super, false);
                }
                io.AddFocusEvent(e.down != 0);
                break;
            default: break;
            }
        }
    }
}
