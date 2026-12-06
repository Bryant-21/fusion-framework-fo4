#include "fusionframework/Game.h"

#include "InteriorCoordinateLimit.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <array>
#include <span>
#include <cstring>
#include <limits>

namespace fusionfixes::interiorlimit {
    namespace {
        // Before an interior builds its Havok world, the min/max lambda of
        // TESObjectCELL::CalcRefCenterPoint moves every placed ref (except lights and actors)
        // whose |x| or |y| exceeds 30000 onto the COC arrival point. Vanilla interiors stay
        // inside about ±24,300, but converted interiors can surround their play space with backdrop
        // cliffs out to about ±105,000, and those cliffs end up piled in the middle. The
        // lambda loads the bound into a register once for all four tests; that load is
        // pointed at +inf. The constant itself can't change: GameVM timer code reads it too.
        // The lambda's separate fIntHavokWorldSizeSC test still pulls in extreme strays.
        constexpr std::ptrdiff_t kOgLoad = 0x43;
        constexpr std::array<std::uint8_t, 4> kOgLoadBytes{ 0xF3, 0x0F, 0x10, 0x3D };  // movss xmm7, [rip+disp32]
        constexpr std::ptrdiff_t kAeLoad = 0x51;
        constexpr std::array<std::uint8_t, 5> kAeLoadBytes{ 0xF3, 0x44, 0x0F, 0x10, 0x05 };  // movss xmm8, [rip+disp32]
        constexpr float kEngineLimit = 30000.0F;

        REL::Trampoline g_trampoline{ "FusionFixes_InteriorCoordinateLimit" };
    }

    void Install()
    {
        const bool og = REX::FModule::IsRuntimeOG();
        const std::span<const std::uint8_t> opcode =
            og ? std::span<const std::uint8_t>{ kOgLoadBytes } : std::span<const std::uint8_t>{ kAeLoadBytes };
        REL::Relocation<std::uintptr_t> lambda{ fusionframework::ids::InteriorCell::CalcRefCenterMinMax };
        const auto load = lambda.address() + (og ? kOgLoad : kAeLoad);
        const auto displacement = load + opcode.size();
        const auto next = displacement + sizeof(std::int32_t);

        if (std::memcmp(reinterpret_cast<const void*>(load), opcode.data(), opcode.size()) != 0) {
            spdlog::warn("interior coordinate limit skipped: interior ref bound load differs from the verified runtimes");
            return;
        }
        std::int32_t original = 0;
        std::memcpy(&original, reinterpret_cast<const void*>(displacement), sizeof(original));
        float bound = 0.0F;
        std::memcpy(&bound, reinterpret_cast<const void*>(next + original), sizeof(bound));
        if (bound != kEngineLimit) {
            spdlog::warn("interior coordinate limit skipped: interior ref bound reads {} instead of {}", bound, kEngineLimit);
            return;
        }

        g_trampoline.create(sizeof(float));
        auto* unlimited = g_trampoline.allocate<float>(std::numeric_limits<float>::infinity());
        const auto distance = static_cast<std::intptr_t>(reinterpret_cast<std::uintptr_t>(unlimited) - next);
        if (distance < std::numeric_limits<std::int32_t>::min() || distance > std::numeric_limits<std::int32_t>::max()) {
            spdlog::error("interior coordinate limit not installed: bound storage is out of rel32 range");
            return;
        }
        if (!REL::WriteSafeData(displacement, static_cast<std::int32_t>(distance))) {
            spdlog::error("interior coordinate limit not installed: could not write the bound load");
            return;
        }
        spdlog::info("interior coordinate limit installed: interior refs past ±30000 keep their authored positions");
    }
}
