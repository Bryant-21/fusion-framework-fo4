#include "fusionframework/Game.h"

#include "ClothOffScreen.h"
#include "ClothOffScreenRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

namespace fusionfixes::clothoffscreen {
    namespace {
        REL::Trampoline g_trampoline{ "FusionFixes_ClothOffScreen" };
    }

    // UpdateClothLOD takes an unrendered NPC's cloth out of the cell's cloth world; BSClothExtraData::SetWorld puts it
    // back in its animated state with prediction reset, so on screen again it snaps to its rest pose and starts over.
    void Install()
    {
        const auto og = VerifiedRuntime("cloth off screen");
        if (!og)
            return;
        using namespace fusionframework::ids::ClothOffScreen;
        const auto function = REL::Relocation<std::uintptr_t>{ UpdateClothLOD }.address();
        const auto site = function + (*og ? kVisibleTestOg : kVisibleTestAe);
        if (!VerifySite("cloth off screen", site, *og ? std::span<const std::uint8_t>{ kLoopOg } : std::span<const std::uint8_t>{ kLoopAe }))
            return;
        const auto replaced = *og ? kReplacedOg : kReplacedAe;
        const auto code = KeepNearStub(*og, site + replaced, function + (*og ? kNoWorldOg : kNoWorldAe));
        g_trampoline.create(128);
        auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(code.size()));
        std::memcpy(stub, code.data(), code.size());
        g_trampoline.write_jmp<5>(site, reinterpret_cast<std::uintptr_t>(stub));
        spdlog::info("cloth off screen installed: NPC cloth within the full-simulation radius keeps simulating out of view");
    }
}
