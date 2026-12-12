#include "fusionframework/Game.h"
#include "fusionframework/Explosions.h"
#include "fusionframework/Hooks.h"

#include "GameIDs.h"
#include "Ordered.h"

namespace fusionframework::explosions {
namespace {
using Spawn = RE::Explosion* (*)(SpawnData&);

detail::Ordered<Listener> listeners;
std::mutex installMutex;
Spawn originalSpawn{};
using Init3D = bool (*)(RE::Explosion*);
detail::Ordered<InitBefore> initBefore;
detail::Ordered<InitAfter> initAfter;
Init3D originalInit3D{};

RE::Explosion* SpawnHook(SpawnData& data)
{
    auto* explosion = originalSpawn(data);
    listeners.ForEach([&](Listener listener) { listener(explosion, data); });
    return explosion;
}

bool Init3DHook(RE::Explosion* explosion)
{
    initBefore.ForEach([&](InitBefore listener) { listener(explosion); });
    const bool initialized = originalInit3D(explosion);
    initAfter.ForEach([&](InitAfter listener) { listener(explosion, initialized); });
    return initialized;
}

bool HookInit3D()
{
    const std::scoped_lock lock(installMutex);
    if (originalInit3D) return true;
    if (!hooks::Install({ids::Explosion::CheckInit3D, reinterpret_cast<void*>(Init3DHook), reinterpret_cast<void**>(&originalInit3D)},
            "explosion 3D"))
        return false;
    spdlog::info("explosions: CheckInit3D detour installed");
    return true;
}
}

bool AddListener(std::int32_t order, Listener listener)
{
    if (!listener) return false;
    {
        const std::scoped_lock lock(installMutex);
        if (!originalSpawn) {
            if (!hooks::Install({ids::Explosion::SpawnExplosion, reinterpret_cast<void*>(SpawnHook),
                                 reinterpret_cast<void**>(&originalSpawn)}, "explosions"))
                return false;
            spdlog::info("explosions: SpawnExplosion detour installed");
        }
    }
    listeners.Add(order, listener);
    return true;
}

bool BeforeInit3D(std::int32_t order, InitBefore listener)
{
    if (!listener || !HookInit3D()) return false;
    initBefore.Add(order, listener);
    return true;
}

bool AfterInit3D(std::int32_t order, InitAfter listener)
{
    if (!listener || !HookInit3D()) return false;
    initAfter.Add(order, listener);
    return true;
}
}
