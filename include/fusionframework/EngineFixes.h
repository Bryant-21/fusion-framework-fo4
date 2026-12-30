#pragma once
// Engine fixes a mod can turn on for the player's game, or ask about.
#include "fusionframework/Game.h"

#include <string_view>

namespace fusionframework::enginefixes {
// `mod` (its name as players know it) piles up loose objects, which makes the 1.11 physics freeze likely
// (docs/fixes/contact-search.md): the fix installs whatever `[Fixes] bContactSearch` says, and the Engine Fixes page names
// the mod. Call from F4SEPlugin_Load, after require::Check; later calls come too late to install it.
void RequireContactSearch(std::string_view mod);

// True when the game no longer records or keeps draws that its own matrix writes would damage ([Fixes] bDrawPackets,
// docs/fixes/draw-packets.md), so a check of every draw for that is not needed. False without the framework, or with one older
// than the fix. Any thread, from kPostLoad on; it does not change while the game runs.
inline bool DrawPacketsGuarded()
{
    using Fn = bool (*)();
    auto* module = ::GetModuleHandleW(L"FusionFramework.dll");
    const auto fn = module ? reinterpret_cast<Fn>(::GetProcAddress(module, "FusionFramework_DrawPacketsGuarded")) : nullptr;
    return fn && fn();
}
}
