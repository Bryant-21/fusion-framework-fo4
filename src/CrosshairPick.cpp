#include "fusionframework/Game.h"
#include "fusionframework/CrosshairPick.h"

#include "GameIDs.h"
#include "Ordered.h"

#include <REL/Trampoline.h>

#include <Windows.h>

#include <array>
#include <cstring>
#include <mutex>

namespace fusionframework::crosshair {
namespace {
using Find = RE::TESObjectREFR* (*)(RE::NiAVObject*);

detail::Ordered<Filter> filters;
std::once_flag installed;
bool hooked{};
std::array<Find, 2> originals{};

template <Cast kCast>
RE::TESObjectREFR* Found(RE::NiAVObject* object)
{
    auto* found = originals[static_cast<std::size_t>(kCast)](object);
    filters.ForEach([&](Filter filter) { found = filter(found, kCast); });
    return found;
}

// A call to `target`, or one another mod already sent to its own code, which the hook then chains.
bool CallsOrChains(std::uintptr_t site, std::uintptr_t target)
{
    if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) return false;
    std::int32_t displacement{};
    std::memcpy(&displacement, reinterpret_cast<const void*>(site + 1), sizeof(displacement));
    const auto callee = site + 5 + displacement;
    if (callee == target) return true;
    MEMORY_BASIC_INFORMATION game{}, memory{};
    return VirtualQuery(reinterpret_cast<const void*>(site), &game, sizeof(game)) &&
           VirtualQuery(reinterpret_cast<const void*>(callee), &memory, sizeof(memory)) && memory.State == MEM_COMMIT &&
           memory.AllocationBase != game.AllocationBase;
}

void Install()
{
    const auto update = REL::Relocation<std::uintptr_t>{ ids::CrosshairPick::UpdatePickRef }.address();
    const auto find = REL::Relocation<std::uintptr_t>{ ids::CrosshairPick::FindReferenceFor3D }.address();
    const std::array sites{ update + ids::CrosshairPick::ActivateCall.offset(), update + ids::CrosshairPick::SightCall.offset() };
    for (const auto site : sites)
        if (!CallsOrChains(site, find)) {
            spdlog::error("crosshair pick: the game's code differs; mods cannot answer for what the crosshair is on");
            return;
        }
    static REL::Trampoline trampoline{ "FusionFramework_CrosshairPick" };
    trampoline.create(32);
    // The game's own answer until write_call returns what it replaced.
    originals.fill(reinterpret_cast<Find>(find));
    originals[0] = reinterpret_cast<Find>(trampoline.write_call<5>(sites[0], &Found<Cast::kActivate>));
    originals[1] = reinterpret_cast<Find>(trampoline.write_call<5>(sites[1], &Found<Cast::kSight>));
    hooked = true;
    spdlog::info("crosshair pick: hooked");
}
}

bool AddFilter(std::int32_t order, Filter filter)
{
    if (!filter) return false;
    std::call_once(installed, Install);
    if (hooked) filters.Add(order, filter);
    return hooked;
}
}
