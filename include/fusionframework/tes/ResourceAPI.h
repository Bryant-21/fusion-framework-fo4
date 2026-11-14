#pragma once

#include <cstdint>
#include <Windows.h>

namespace RE {
class Actor;
class ActorValueInfo;
class ActorValueOwner;
class EffectItem;
class MagicItem;
}

namespace fusionframework::tes {
inline constexpr std::uint32_t kResourceAbi = 1;

struct ResourcePool {
    std::uint32_t size = sizeof(ResourcePool);
    RE::ActorValueInfo* value{};
    RE::ActorValueInfo* rate{};
    RE::ActorValueInfo* multiplier{};
    RE::ActorValueInfo* delay{};
    float combatMultiplier{};
    float damageDelay{};
    const void* context{};
    float (*adjustCost)(const void*, const RE::ActorValueOwner*, float, int){};
    float (*effectCost)(const void*, const RE::EffectItem*, RE::Actor*){};
};

struct SpellBinding {
    const RE::MagicItem* spell{};
    std::uint32_t pool{};
};

struct ResourceAPI {
    std::uint32_t size;
    std::uint32_t version;
    // GameDataReady only; contexts and callbacks must remain alive until process exit.
    bool (*registerPools)(const char* owner, const ResourcePool*, std::uint32_t, const SpellBinding*, std::uint32_t);
};

inline const ResourceAPI* FindResources()
{
    auto module = GetModuleHandleW(L"FusionFramework.dll");
    auto get = module ? reinterpret_cast<const ResourceAPI* (*)()>(GetProcAddress(module, "FusionFramework_GetResourceAPI")) : nullptr;
    const auto* api = get ? get() : nullptr;
    return api && api->version == kResourceAbi && api->size >= sizeof(ResourceAPI) && api->registerPools ? api : nullptr;
}
}
