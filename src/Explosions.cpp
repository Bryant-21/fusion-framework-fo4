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

RE::Explosion* SpawnHook(SpawnData& data)
{
    auto* explosion = originalSpawn(data);
    listeners.ForEach([&](Listener listener) { listener(explosion, data); });
    return explosion;
}
}

bool AddListener(std::int32_t order, Listener listener)
{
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
}
