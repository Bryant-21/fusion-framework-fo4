#include "fusionframework/Game.h"
#include "fusionframework/PlayerUpdate.h"

#include "Ordered.h"

#include <mutex>

namespace fusionframework::player {
namespace {
using Update = void (*)(RE::PlayerCharacter*, float);

detail::Ordered<Listener> before;
detail::Ordered<Listener> after;
std::once_flag hooked;
Update originalUpdate{};

void Hook(RE::PlayerCharacter* player, float delta)
{
    before.ForEach([&](Listener listener) { listener(player, delta); });
    originalUpdate(player, delta);
    after.ForEach([&](Listener listener) { listener(player, delta); });
}

void Add(detail::Ordered<Listener>& listeners, std::int32_t order, Listener listener)
{
    std::call_once(hooked, [] {
        REL::Relocation<std::uintptr_t> table{RE::VTABLE::PlayerCharacter[0]};
        originalUpdate = reinterpret_cast<Update>(table.write_vfunc(0xCF, &Hook));
        spdlog::info("player: PlayerCharacter::Update (vtable 0xCF) hooked");
    });
    listeners.Add(order, listener);
}
}

void BeforeUpdate(std::int32_t order, Listener listener) { Add(before, order, listener); }

void OnUpdate(std::int32_t order, Listener listener) { Add(after, order, listener); }
}
