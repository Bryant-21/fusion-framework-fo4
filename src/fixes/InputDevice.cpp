#include "fusionframework/Game.h"

#include "InputDevice.h"

#include "fusionframework/InputHandlers.h"
#include "fusionui/FusionUI.h"
#include "game/GameState.h"

#include <RE/Fallout.h>

#include <atomic>
#include <cstddef>

namespace fusionfixes::inputdevice {
    namespace {
        using ConnectedFn = bool (*)(const RE::BSInputDevice*);
        ConnectedFn originalConnected{};
        // True until the first input, so a controller plugged in from the start has the title screen as before.
        std::atomic_bool usesPad{true};

        // The engine asks "connected?" for "in use?": look, cursor, movies and button names all go by it.
        bool PadConnected(const RE::BSInputDevice* pad) { return usesPad && originalConnected(pad); }

        // A connected pad makes the game ignore the keyboard and mouse (ControlMap::ignoreKeyboardMouse), and its
        // DisconnectHandler refreshes every menu's buttons. Both run again here for the device in use.
        void TellGame(RE::MenuControls& controls, bool pad) {
            alignas(RE::DeviceConnectEvent) std::byte storage[sizeof(RE::DeviceConnectEvent)]{};
            auto* event = reinterpret_cast<RE::DeviceConnectEvent*>(storage);
            event->connected = pad;
            reinterpret_cast<RE::BSInputEventUser*>(controls.disconnectHandler)->OnDeviceConnectEvent(event);
        }

        // After the game's handlers and Fusion UI's, which sees the device each event came from.
        class Follower final : public RE::BSInputEventUser {
        public:
            bool ShouldHandleEvent(const RE::InputEvent*) override {
                auto* controls = RE::MenuControls::GetSingleton();
                const auto* map = RE::ControlMap::GetSingleton();
                const auto* devices = RE::BSInputDeviceManager::GetSingleton();
                const auto* gamepad = devices ? devices->GetGamepad() : nullptr;
                if (!controls || !controls->disconnectHandler || !map || !gamepad) return false;
                const bool pad = originalConnected(gamepad) && fusionui::ActiveDevice() == fusionui::Device::Gamepad;
                if (pad == usesPad && map->ignoreKeyboardMouse == ignored_) return false;
                usesPad = pad;
                TellGame(*controls, pad);
                ignored_ = map->ignoreKeyboardMouse;
                spdlog::info("input device: the game follows the {}", pad ? "controller" : "keyboard and mouse");
                return false;
            }

        private:
            bool ignored_{};
        };
        Follower follower;
    }

    void Install() {
        if (const auto* swapper = fusionui::game::GameState::InputSwapper()) {
            spdlog::info("input device: {} is loaded; it picks the device", swapper);
            return;
        }
        const auto* devices = RE::BSInputDeviceManager::GetSingleton();
        const auto* gamepad = devices ? devices->GetGamepad() : nullptr;
        if (!gamepad) {
            spdlog::warn("input device: no gamepad handler; the game picks the device");
            return;
        }
        constexpr std::size_t kIsConnected = 3;
        REL::Relocation<std::uintptr_t> vtable{*reinterpret_cast<const std::uintptr_t*>(gamepad)};
        originalConnected = reinterpret_cast<const ConnectedFn*>(vtable.address())[kIsConnected];
        vtable.write_vfunc(kIsConnected, &PadConnected);
        fusionframework::input::Register(&follower);
        spdlog::info("input device: keyboard, mouse and controller work together");
    }
}
