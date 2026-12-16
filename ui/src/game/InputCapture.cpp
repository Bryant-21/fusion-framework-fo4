#include <F4SE/F4SE.h>
#include <RE/Fallout.h>

#include "fusionframework/InputHandlers.h"
#include "game/InputCapture.h"
#include "game/GameState.h"
#include "game/Host.h"
#include "game/KeybindingsRuntime.h"

#include <cstdint>
#include <mutex>
#include <set>

namespace fusionui::game::InputCapture {
    namespace {
        core::RawDevice Device(RE::INPUT_DEVICE d) {
            switch (d) {
            case RE::INPUT_DEVICE::kKeyboard: return core::RawDevice::Keyboard;
            case RE::INPUT_DEVICE::kMouse: return core::RawDevice::Mouse;
            case RE::INPUT_DEVICE::kGamepad: return core::RawDevice::Gamepad;
            default: return core::RawDevice::Other;
            }
        }

        class Sink : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent* e) override {
                if (!e) return false;
                if (Host::Get().WantsGameState()) {
                    if (const auto* press = e->As<RE::ButtonEvent>(); press && press->value == 0) KeybindingsRuntime::OnButton(*press);
                    return true;
                }
                // The game keeps this input, but overlays and screens over game menus draw glyphs for its device.
                if (const auto* stick = e->As<RE::ThumbstickEvent>())
                    Host::Get().OnRawInput({core::RawKind::Thumbstick, core::RawDevice::Gamepad, static_cast<std::uint32_t>(stick->idCode), 0, 0, stick->xValue, stick->yValue, 0}, false);
                else if (const auto* move = e->As<RE::MouseMoveEvent>())
                    Host::Get().OnRawInput({core::RawKind::MouseMove, core::RawDevice::Mouse, 0, 0, 0, static_cast<float>(move->mouseInputX),
                                            static_cast<float>(move->mouseInputY), 0}, false);
                else if (const auto* press = e->As<RE::ButtonEvent>())
                    Host::Get().OnRawInput({core::RawKind::Button, Device(press->device.get()), static_cast<std::uint32_t>(press->idCode), press->value, press->heldDownSecs, 0, 0, 0}, false);
                if (e->eventType == RE::INPUT_EVENT_TYPE::kButton) KeybindingsRuntime::OnButton(*e->As<RE::ButtonEvent>());
                const auto* button = e->eventType == RE::INPUT_EVENT_TYPE::kButton ? e->As<RE::ButtonEvent>() : nullptr;
                if (button && LeftMouse(*button)) {
                    if (button->QJustPressed()) clicking_ = Host::Get().ClaimClick();
                    if (clicking_) return true;
                }
                std::scoped_lock guard(heldLock_);
                // A Menu Framework mod can keep a release from us: a new press is the game's again.
                if (button && button->QJustPressed()) held_.erase(Key(*button));
                return button && held_.contains(Key(*button));
            }
            void OnButtonEvent(const RE::ButtonEvent* e) override {
                const_cast<RE::ButtonEvent*>(e)->disabled = true;
                {
                    // A key that closes the UI (Esc, B) is still down afterwards; its repeats and its
                    // release must not reach the game, or Esc opens the pause menu.
                    std::scoped_lock guard(heldLock_);
                    if (e->value > 0.0F) held_.insert(Key(*e));
                    else held_.erase(Key(*e));
                }
                // disabled only hides the user event. The title menu under MOD SETTINGS would still take the keys
                // (Enter would press its selected row), and the Pip-Boy under a pad would search its tabs. So the
                // events are stopped there.
                if (GameState::StopsHeldInput()) const_cast<RE::ButtonEvent*>(e)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                if (!Host::Get().WantsGameState()) {
                    // A press on an overlay's hint: its repeats and release are the overlay's too, not the menu's under it.
                    if (clicking_ && LeftMouse(*e)) {
                        const_cast<RE::ButtonEvent*>(e)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                        if (e->value == 0.0F) {
                            clicking_ = false;
                            Host::Get().ReleaseClick();
                        }
                    }
                    return;
                }
                Host::Get().OnRawInput({core::RawKind::Button, Device(e->device.get()), static_cast<std::uint32_t>(e->idCode), e->value, e->heldDownSecs, 0, 0, 0});
            }
            void OnThumbstickEvent(const RE::ThumbstickEvent* e) override {
                const_cast<RE::ThumbstickEvent*>(e)->disabled = true;
                if (GameState::StopsHeldInput()) const_cast<RE::ThumbstickEvent*>(e)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
                Host::Get().OnRawInput({core::RawKind::Thumbstick, core::RawDevice::Gamepad, static_cast<std::uint32_t>(e->idCode), 0, 0, e->xValue, e->yValue, 0});
            }
            void OnCharacterEvent(const RE::CharacterEvent* e) override {
                Host::Get().OnRawInput({core::RawKind::Character, core::RawDevice::Keyboard, 0, 0, 0, 0, 0, e->charCode});
                // Characters carry no disabled flag; only a stop keeps them from the UI menu stack,
                // which processes the queue after MenuControls.
                if (Host::Get().FocusedCapturesCharacters())
                    const_cast<RE::CharacterEvent*>(e)->handled = RE::InputEvent::HANDLED_RESULT::kStop;
            }
            void OnMouseMoveEvent(const RE::MouseMoveEvent* e) override {
                Host::Get().OnRawInput({core::RawKind::MouseMove, core::RawDevice::Mouse, 0, 0, 0,
                                        static_cast<float>(e->mouseInputX), static_cast<float>(e->mouseInputY), 0});
            }

        private:
            static bool LeftMouse(const RE::ButtonEvent& e) { return e.device.get() == RE::INPUT_DEVICE::kMouse && e.idCode == 0; }
            static std::uint64_t Key(const RE::ButtonEvent& e) {
                return (static_cast<std::uint64_t>(e.device.underlying()) << 32) | static_cast<std::uint32_t>(e.idCode);
            }

            std::mutex heldLock_;
            std::set<std::uint64_t> held_;
            bool clicking_{};
        };
        Sink sink;
    }

    void Install() { EnsureFront(); }

    void EnsureFront() { fusionframework::input::RegisterFront(&sink); }
}
