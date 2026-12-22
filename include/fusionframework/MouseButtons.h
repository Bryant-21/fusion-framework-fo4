#pragma once
#include "fusionframework/Game.h"

namespace fusionframework::input {
// [Controls] bSwapMouseButtons in FusionFramework.toml, the one switch for every mod that gives each hand a mouse
// button: true puts the right hand on the left button and the left hand on the right one, Fallout 4's own order. False
// without the framework, or with one older than the switch, which has no export to ask. Any thread.
inline bool MouseButtonsSwapped()
{
    using Fn = bool (*)();
    auto* module = ::GetModuleHandleW(L"FusionFramework.dll");
    const auto fn = module ? reinterpret_cast<Fn>(::GetProcAddress(module, "FusionFramework_MouseButtonsSwapped")) : nullptr;
    return fn && fn();
}
}
