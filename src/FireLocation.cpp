#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"

#include "FireLocation.h"
#include "GameIDs.h"
#include "Ordered.h"

#include <mutex>

namespace fusionframework::firelocation {
namespace {
using OffsetFn = bool (*)(RE::Actor*, std::uint32_t, const void*, const void*, RE::NiPoint3*);
OffsetFn originalOffset{};
detail::Ordered<Provider> providers;
std::mutex installMutex;

bool Offset(RE::Actor* actor, std::uint32_t equipIndex, const void* stance, const void* aimAngles, RE::NiPoint3* offset)
{
    bool found = originalOffset(actor, equipIndex, stance, aimAngles, offset);
    if (!found && actor)
        providers.ForEach([&](Provider provider) { found = found || provider(*actor, equipIndex, *offset); });
    return found;
}
}

bool Provide(std::int32_t order, Provider provider)
{
    {
        const std::scoped_lock lock(installMutex);
        if (!originalOffset &&
            !hooks::Install({ ids::AnimationBridge::GetFireLocationOffset, reinterpret_cast<void*>(&Offset), reinterpret_cast<void**>(&originalOffset) }, "fire location"))
            return false;
    }
    providers.Add(order, provider);
    return true;
}
}
