#include "fusionframework/Game.h"
#include "fusionframework/InputHandlers.h"

#include "FrameworkToml.h"
#include "Ordered.h"
#include "core/HandlerQueue.h"

#include <RE/Fallout.h>

#include <cstdint>
#include <mutex>
#include <utility>

namespace fusionframework::input {
namespace {
using Queue = fusionui::core::HandlerQueue<RE::BSInputEventUser*>;
Queue changes;

// Only MenuControls' dispatch (vfunc 0) walks its handlers, one call at a time: on the main thread, in the UI job or,
// during a load, on the job serving thread. Before it starts no walk is running. An F4SE task is not such a point:
// kGameDataReady handlers run on a loader thread, and a load's FlushQueues runs tasks while the serving thread walks.
struct Dispatch {
    static void thunk(RE::MenuControls* self, const RE::InputEvent* head)
    {
        changes.Apply(self->handlers);
        func(self, head);
    }
    static inline REL::Relocation<decltype(thunk)> func;
};

void Post(RE::BSInputEventUser* user, Queue::Op op)
{
    auto* controls = RE::MenuControls::GetSingleton();
    if (!controls || !user) return;
    static std::once_flag hooked;
    std::call_once(hooked, [controls] {
        // The live vtable: generated vtable ids differ across runtimes. func is armed from the slot first, since
        // input can run between write_vfunc publishing the slot and returning the original.
        REL::Relocation<std::uintptr_t> vtable{ *reinterpret_cast<std::uintptr_t*>(controls) };
        Dispatch::func = *reinterpret_cast<const std::uintptr_t*>(vtable.address());
        vtable.write_vfunc(0, Dispatch::thunk);
    });
    changes.Post(user, op);
}
}

void Register(RE::BSInputEventUser* user) { Post(user, Queue::Op::kAppend); }
void RegisterFront(RE::BSInputEventUser* user) { Post(user, Queue::Op::kFront); }
void Unregister(RE::BSInputEventUser* user) { Post(user, Queue::Op::kRemove); }

namespace {
constexpr std::size_t kButtons = 5;
using ButtonFn = void (*)(void*, const RE::ButtonEvent*);
ButtonFn originalButtons[kButtons]{};
detail::Ordered<ButtonHandler> buttonHandlers[kButtons];
detail::Ordered<ButtonObserver> buttonObservers[kButtons];
std::once_flag buttonHooked[kButtons];

template <std::size_t Index>
void OnButton(void* handler, const RE::ButtonEvent* event)
{
    auto& own = *const_cast<RE::ButtonEvent*>(event);
    const float value = own.value;
    const float held = own.heldDownSecs;
    const RE::BSFixedString name = own.strUserEvent;
    bool consumed{};
    buttonHandlers[Index].ForEach([&](ButtonHandler button) { consumed = consumed || button(handler, own); });
    if (!consumed) originalButtons[Index](handler, event);
    own.value = value;
    own.heldDownSecs = held;
    own.strUserEvent = name;
    buttonObservers[Index].ForEach([&](ButtonObserver observer) { observer(handler, own); });
}

template <std::size_t Index>
bool HookButton()
{
    std::call_once(buttonHooked[Index], [] {
        static constexpr REL::ID tables[kButtons]{ RE::VTABLE::ReadyWeaponHandler[0], RE::VTABLE::AttackBlockHandler[0],
            RE::VTABLE::MeleeThrowHandler[0], RE::VTABLE::ActivateHandler[0], RE::VTABLE::FavoritesManager[1] };
        REL::Relocation<std::uintptr_t> table{ tables[Index] };
        // write_vfunc publishes the slot before it returns the original: an event can arrive in between.
        originalButtons[Index] = reinterpret_cast<const ButtonFn*>(table.address())[8];
        table.write_vfunc(8, &OnButton<Index>);
        spdlog::info("input: button handler {} (vtable slot 8) hooked", Index);
    });
    return originalButtons[Index] != nullptr;
}

bool Hook(Button button)
{
    switch (button) {
    case Button::kReadyWeapon: return HookButton<0>();
    case Button::kAttackBlock: return HookButton<1>();
    case Button::kMeleeThrow: return HookButton<2>();
    case Button::kActivate: return HookButton<3>();
    case Button::kFavorites: return HookButton<4>();
    }
    return false;
}
}

bool AddButtonHandler(Button button, std::int32_t order, ButtonHandler handler)
{
    if (!handler || !Hook(button)) return false;
    buttonHandlers[std::to_underlying(button)].Add(order, handler);
    return true;
}

bool AddButtonObserver(Button button, std::int32_t order, ButtonObserver observer)
{
    if (!observer || !Hook(button)) return false;
    buttonObservers[std::to_underlying(button)].Add(order, observer);
    return true;
}
}

// fusionframework/MouseButtons.h asks this by name, so a mod built on these headers still runs on an older DLL.
extern "C" __declspec(dllexport) bool FusionFramework_MouseButtonsSwapped()
{
    return fusionframework::FrameworkToml().LoadShared()->GetBool("Controls", "bSwapMouseButtons", false);
}
