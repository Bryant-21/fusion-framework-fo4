#pragma once

#include <cstdint>

// Ground with more texture layers than the game draws no longer renders black (docs/fixes/overloaded-land.md).
namespace fusionfixes::overloadedland {
    using CreateGeometry = void (*)(RE::TESObjectLAND::LoadedLandData*, std::uint32_t);
    // At kGameDataReady, after denseland::Install: both change TESObjectLAND::CreateGeometry, which this DLL hooks once.
    void Install();
    // a_build with the quadrant's layers fitted to what the game draws; a plain call while the fix is off.
    void Build(RE::TESObjectLAND::LoadedLandData* a_data, std::uint32_t a_quad, CreateGeometry a_build);
}
