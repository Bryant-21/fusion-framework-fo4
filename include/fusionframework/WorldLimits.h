#pragma once
// No <Windows.h>: consumers that keep it out (its near and far macros) include this too.
#include <REX/W32/KERNEL32.h>

#include <cstdint>

namespace RE {
class hknpBSWorld;
}

namespace fusionframework::worldlimits {
// [WorldLimits] in FusionFramework.toml, one pair of switches for every mod: bDisableHeightLimits lets anything outdoors
// stay above the ceiling the game keeps over the loaded land, bDisableBorders lets the player past a world's border
// regions. Both act at once. These ask the framework by name, so a mod built on these headers still runs on an older
// DLL: there the getters answer false and the setters do nothing.
enum class Limit : std::uint32_t { Height = 0, Borders = 1 };

namespace detail {
inline void* Export(const char* name)
{
    const auto module = REX::W32::GetModuleHandleW(L"FusionFramework.dll");
    return module ? REX::W32::GetProcAddress(module, name) : nullptr;
}
}

// Whether this framework has the switches at all. Any thread.
inline bool Available() { return detail::Export("FusionFramework_SetWorldLimitOff") != nullptr; }

// Any thread.
inline bool Off(Limit limit)
{
    const auto fn = reinterpret_cast<bool (*)(std::uint32_t)>(detail::Export("FusionFramework_WorldLimitOff"));
    return fn && fn(static_cast<std::uint32_t>(limit));
}

// Saves the switch to FusionFramework.toml and applies it on the next game frame. False when it was not saved.
inline bool SetOff(Limit limit, bool off)
{
    const auto fn = reinterpret_cast<bool (*)(std::uint32_t, bool)>(detail::Export("FusionFramework_SetWorldLimitOff"));
    return fn && fn(static_cast<std::uint32_t>(limit), off);
}

// Asked, on the game thread, for a body outdoors above the loaded-area ceiling: true keeps it where it is even with
// Disable Height Limits off (an aircraft's chassis). `body` is the hknpBodyId's value in `world`.
using WarpExemption = bool (*)(const RE::hknpBSWorld* world, std::uint32_t body);

// Adds an exemption for the rest of the session. False on a framework without it: there the body is warped as usual.
inline bool AddWarpExemption(WarpExemption exempt)
{
    const auto fn = reinterpret_cast<bool (*)(WarpExemption)>(detail::Export("FusionFramework_AddWarpExemption"));
    return fn && fn(exempt);
}
}
