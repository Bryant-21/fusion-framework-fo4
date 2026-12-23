#include "fusionframework/Game.h"

#include "OverloadedLand.h"
#include "OverloadedLandRules.h"
#include "PatchRuntime.h"
#include "../terrain/DenseLand.h"

#include <atomic>

namespace fusionfixes::overloadedland {
    namespace {
        std::atomic_bool g_on{};
        std::atomic_bool g_logged{};
        CreateGeometry g_original = nullptr;

        struct QuadLayers {
            Weights weights;
            std::array<RE::TESLandTexture*, kSlots> lands;
        };

        void SwapLayers(RE::TESObjectLAND::LoadedLandData& a_data, std::uint32_t a_quad, QuadLayers& a_layers)
        {
            std::swap(a_layers.weights, a_data.percentArrays[a_quad]);
            std::swap_ranges(a_layers.lands.begin(), a_layers.lands.end(), a_data.quadTextureArray[a_quad]);
        }

        bool SwapInFittedLayers(RE::TESObjectLAND::LoadedLandData& a_data, std::uint32_t a_quad, QuadLayers& a_layers)
        {
            std::array<const void*, kSlots> sets{};
            for (std::size_t i = 0; i < kSlots; ++i) {
                a_layers.lands[i] = a_data.quadTextureArray[a_quad][i];
                sets[i] = a_layers.lands[i] ? a_layers.lands[i]->textureSet : nullptr;
            }
            std::memcpy(a_layers.weights, a_data.percentArrays[a_quad], sizeof(Weights));
            const auto* base = a_data.defQuadTexture[a_quad];
            if (!FitToBudget(a_layers.lands, sets, base ? base->textureSet : nullptr, a_layers.weights))
                return false;
            SwapLayers(a_data, a_quad, a_layers);
            return true;
        }

        void Hook(RE::TESObjectLAND::LoadedLandData* a_data, std::uint32_t a_quad) { Build(a_data, a_quad, g_original); }
    }

    void Build(RE::TESObjectLAND::LoadedLandData* a_data, std::uint32_t a_quad, CreateGeometry a_build)
    {
        QuadLayers layers;
        const bool fitted = g_on.load(std::memory_order_relaxed) && a_data && a_quad < 4 && SwapInFittedLayers(*a_data, a_quad, layers);
        a_build(a_data, a_quad);
        if (!fitted)
            return;
        // Grass, footsteps and later builds read the authored layers.
        SwapLayers(*a_data, a_quad, layers);
        if (!g_logged.exchange(true))
            spdlog::info("overloaded land: first quadrant refitted, cell ({},{}) quadrant {}", a_data->cellX, a_data->cellY, a_quad);
    }

    void Install()
    {
        if (!VerifiedRuntime("overloaded land"))
            return;
        if (!fusionframework::denseland::LandHooked() &&
            !fusionframework::hooks::Install({ RE::ID::TESObjectLAND::CreateGeometry, &Hook, reinterpret_cast<void**>(&g_original) }, "overloaded land"))
            return;
        g_on = true;
        spdlog::info("overloaded land fix installed");
    }
}
