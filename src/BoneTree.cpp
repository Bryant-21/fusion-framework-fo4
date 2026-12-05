#include "fusionframework/Game.h"
#include "fusionframework/BoneTree.h"

#include "Ordered.h"

#include <mutex>

namespace fusionframework::bonetree {
namespace {
using Pass = void (*)(RE::BSFlattenedBoneTree*, RE::NiUpdateData&, std::uint32_t);

detail::Ordered<Listener> before;
detail::Ordered<Listener> after;
std::once_flag hooked;
Pass originals[3]{};

template <std::size_t Slot>
void Hook(RE::BSFlattenedBoneTree* tree, RE::NiUpdateData& data, std::uint32_t flags)
{
    if (tree) before.ForEach([&](Listener listener) { listener(*tree, data, flags); });
    originals[Slot](tree, data, flags);
    if (tree) after.ForEach([&](Listener listener) { listener(*tree, data, flags); });
}

void Add(detail::Ordered<Listener>& listeners, std::int32_t order, Listener listener)
{
    if (!listener) return;
    std::call_once(hooked, [] {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::BSFlattenedBoneTree[0] };
        // write_vfunc publishes the slot before it returns the original: a pass can run on another thread in between.
        const auto* slots = reinterpret_cast<const Pass*>(table.address());
        for (std::size_t index = 0; index < 3; ++index) originals[index] = slots[0x30 + index];
        table.write_vfunc(0x30, &Hook<0>);
        table.write_vfunc(0x31, &Hook<1>);
        table.write_vfunc(0x32, &Hook<2>);
        spdlog::info("bonetree: BSFlattenedBoneTree node passes (vtable 0x30..0x32) hooked");
    });
    listeners.Add(order, listener);
}
}

void BeforePass(std::int32_t order, Listener listener) { Add(before, order, listener); }

void AfterPass(std::int32_t order, Listener listener) { Add(after, order, listener); }
}
