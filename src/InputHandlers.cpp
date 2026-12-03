#include "fusionframework/InputHandlers.h"

#include "core/HandlerQueue.h"

#include <RE/Fallout.h>

#include <cstdint>
#include <mutex>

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
}
