#include "fusionframework/Game.h"
#include "WetnessMaterialFlag.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"
#include <REL/Trampoline.h>

namespace fusionfixes::wetnessflag
{
    namespace
    {
        // mov rax, [rdi+58h] (the property's material); mov byte ptr [rax+0D5h], 1
        constexpr std::array<std::uint8_t, 11> kStock{ 0x48, 0x8B, 0x47, 0x58, 0xC6, 0x80, 0xD5, 0x00, 0x00, 0x00, 0x01 };
        // mov rcx, [rdi+58h]; room for the call; nop
        constexpr std::array<std::uint8_t, 11> kChecked{ 0x48, 0x8B, 0x4F, 0x58, 0x90, 0x90, 0x90, 0x90, 0x90, 0x66, 0x90 };
        constexpr std::ptrdiff_t kCall = 4;
        constexpr std::ptrdiff_t kWetnessReflections = 0xD5;

        REL::Trampoline g_trampoline{ "FusionFixes_WetnessMaterialFlag" };

        // Only the environment map material has this flag. The other materials can end before it (the default one is
        // 0xC0 bytes), and the game's write then lands in the next heap block: with Addictol's memory manager that is
        // the next material's vtable, and the game crashes when it uses or frees that material.
        void SetWetnessReflections(RE::BSShaderMaterial* a_material)
        {
            if (a_material->GetFeature() == RE::BSShaderMaterial::Feature::kEnvmap)
                *(reinterpret_cast<bool*>(a_material) + kWetnessReflections) = true;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("wetness material flag");
        if (!og)
            return;
        using namespace fusionframework::ids::WetnessMaterialFlag;
        const auto site = REL::Relocation<std::uintptr_t>{ SetupDataLightingShader }.address() +
                          (*og ? kFlagWriteOffsetOg : kFlagWriteOffsetAe);
        if (!VerifySite("wetness material flag", site, kStock))
            return;
        g_trampoline.create(16);
        if (!REL::WriteSafe(site, kChecked.data(), kChecked.size())) {
            spdlog::error("wetness material flag not installed: could not write the check");
            return;
        }
        g_trampoline.write_call<5>(site + kCall, &SetWetnessReflections);
        spdlog::info("wetness material flag: set only on environment map materials");
    }
}
