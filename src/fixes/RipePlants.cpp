#include "fusionframework/Game.h"
#include "RipePlants.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

namespace fusionfixes::ripeplants {
    namespace {
        // The only trace of a harvest in a save: a plant whose changes have it loads as harvested.
        constexpr std::uint32_t kHarvestedChange = 0x200000;

        using SetEmpty_t = void (*)(RE::TESObjectREFR*, bool);
        SetEmpty_t g_setEmpty = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_RipePlants" };

        void SetEmptyAndForgetHarvest(RE::TESObjectREFR* a_plant, bool a_empty)
        {
            g_setEmpty(a_plant, a_empty);
            if (!a_empty)
                a_plant->RemoveChange(kHarvestedChange);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("ripe plants");
        if (!og)
            return;
        using namespace fusionframework::ids::RipePlants;
        const auto ng = REX::FModule::GetExecutingModule().GetFileVersion() == REL::Version(1, 10, 984, 0);
        const auto setEmpty = REL::Relocation<std::uintptr_t>{ SetEmpty }.address();
        const auto script = REL::Relocation<std::uintptr_t>{ SetHarvested }.address() + kScriptCallOffset;
        // Inside the function, so Fusion World's hook on its entry stays as it is.
        const auto reset = REL::Relocation<std::uintptr_t>{ HandleExpiredReferences }.address() +
            (*og ? kResetCallOffsetOg : ng ? kResetCallOffsetNg : kResetCallOffsetAe);
        for (const auto site : { script, reset }) {
            if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, setEmpty)) {
                spdlog::warn("ripe plants unchanged: {:X} does not hold the expected call", site);
                return;
            }
        }
        g_setEmpty = reinterpret_cast<SetEmpty_t>(setEmpty);
        g_trampoline.create(32);
        g_trampoline.write_call<5>(script, &SetEmptyAndForgetHarvest);
        g_trampoline.write_call<5>(reset, &SetEmptyAndForgetHarvest);
        spdlog::info("ripe plants: a plant that is ripe again stays ripe in saves");
    }
}
