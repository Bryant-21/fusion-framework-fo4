#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/Projectiles.h"

#include "Ordered.h"

#include <mutex>

namespace fusionframework::projectiles {
namespace {
// Projectile::SetOriginAndDirection(ProjectileLaunchData&), OG and AE named in redb.
constexpr REL::ID kSetOriginAndDirection{ 1314608, 2236960, 2236960 };

using AimFn = bool (*)(RE::ProjectileLaunchData&);
AimFn originalAim{};
detail::Ordered<AimListener> afterAim;
std::mutex installMutex;

bool Aim(RE::ProjectileLaunchData& data)
{
    bool aimed = originalAim(data);
    afterAim.ForEach([&](AimListener listener) { aimed = listener(data, aimed); });
    return aimed;
}
}

bool AfterAim(std::int32_t order, AimListener listener)
{
    if (!listener) return false;
    {
        const std::scoped_lock lock(installMutex);
        if (!originalAim &&
            !hooks::Install({ kSetOriginAndDirection, reinterpret_cast<void*>(&Aim), reinterpret_cast<void**>(&originalAim) }, "projectile aim"))
            return false;
    }
    afterAim.Add(order, listener);
    return true;
}
}
