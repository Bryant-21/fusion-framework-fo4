#pragma once
// Which controls the game has on. Header-only, so it works with every FusionFramework.dll.
#include <RE/Fallout.h>

#include <cstddef>
#include <cstdint>

namespace fusionframework::input {
// RE::UserEvents::USER_EVENT_FLAG and RE::OtherInputEvents::OTHER_EVENT_FLAG bits. A forced one is on even while a layer has it off.
struct Flags {
    std::uint32_t user{}, other{}, forcedUser{}, forcedOther{};
};

// CommonLib has BSInputEnableManager's cacheLock to layerLock 4 bytes too low: locking its cacheLock writes into the owner word of
// the engine's lock and can hang the game. The words are read without the lock, so this never waits.
inline Flags ReadFlags(const RE::BSInputEnableManager& manager)
{
    const auto* words = reinterpret_cast<const volatile std::uint32_t*>(reinterpret_cast<const std::byte*>(&manager) + 0x118);
    return {words[0], words[1], words[2], words[3]};
}
}
