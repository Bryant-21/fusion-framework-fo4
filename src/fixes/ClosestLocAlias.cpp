#include "fusionframework/Game.h"
#include "ClosestLocAlias.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

namespace fusionfixes::closestlocalias
{
    namespace
    {
        using GetAliasedLocFn = void* (*)(void*, std::uint32_t);
        GetAliasedLocFn g_getAliasedLoc = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_ClosestLocAlias" };

        // FindLocForAlias reads only the world marker handle (+0x70) of the "closest to" location; a zero handle
        // resolves to no reference, and the engine then fills the alias without the closest-to ordering.
        alignas(16) std::byte g_noLocation[0x100]{};

        // A location alias filled "closest to" another location alias reads that alias's location unchecked. An
        // empty one (the player's current location in a cell with no location: converted FO3/FNV interiors, as
        // Sim Settlements 2's map-marker quest fills it) crashes TESQuest::FindLocForAlias.
        void* AliasedLocOrNone(void* a_quest, std::uint32_t a_aliasID)
        {
            auto* location = g_getAliasedLoc(a_quest, a_aliasID);
            return location ? location : g_noLocation;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("closest location alias");
        if (!og)
            return;
        using namespace fusionframework::ids::ClosestLocAlias;
        const auto site = REL::Relocation<std::uintptr_t>{ FindLocForAlias }.address() +
                          (*og ? kClosestCallOffsetOg : kClosestCallOffsetAe);
        const auto target = REL::Relocation<std::uintptr_t>{ GetAliasedLoc }.address();
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
            spdlog::warn("closest location alias unchanged: FindLocForAlias call site does not call GetAliasedLoc");
            return;
        }
        g_trampoline.create(16);
        g_getAliasedLoc = reinterpret_cast<GetAliasedLocFn>(g_trampoline.write_call<5>(site, &AliasedLocOrNone));
        spdlog::info("closest location alias: an empty closest-to location alias no longer crashes FindLocForAlias");
    }
}
