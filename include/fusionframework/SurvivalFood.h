#pragma once
#include <REX/W32/KERNEL32.h>

#include <cstdint>

namespace fusionframework::survivalfood {
// How much a food or drink counts for hunger and thirst, where its price says nothing about that (converted games). Fallout
// 4's Survival script gets this number instead of the price; what kind it is stays with its keywords. Any thread.
namespace detail {
inline void* Export(const char* name)
{
    const auto module = REX::W32::GetModuleHandleW(L"FusionFramework.dll");
    return module ? REX::W32::GetProcAddress(module, name) : nullptr;
}
}

// -1 when nobody set one: then the price counts.
inline std::int32_t Value(std::uint32_t formID)
{
    static const auto fn = reinterpret_cast<std::int32_t (*)(std::uint32_t)>(detail::Export("FusionFramework_SurvivalFoodValue"));
    return fn ? fn(formID) : -1;
}

// kGameDataReady. False when it can't count, such as on an older framework.
inline bool SetValue(std::uint32_t formID, std::int32_t value)
{
    static const auto fn = reinterpret_cast<bool (*)(std::uint32_t, std::int32_t)>(detail::Export("FusionFramework_SetSurvivalFoodValue"));
    return fn && fn(formID, value);
}
}
