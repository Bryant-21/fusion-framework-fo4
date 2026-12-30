#include "fusionframework/Game.h"

#include "SunShadowCasters.h"
#include "SunShadowCastersRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "../PrecombinedInternal.h"

#include <atomic>
#include <intrin.h>

// Every frame the engine makes a mask of the places where a sun shadow could be seen and skips casters that reach none of
// them. It then adds the box of every visible moving object to the mask. Distant land, water, cloud cards and lit lamps
// count as moving, and their boxes are cubes around their spheres: one of them covers the whole mask with a depth far under
// the ground, and every caster passes. Tight boxes of the ground in view take their place: the mask itself covers only what
// the visibility files leave open, and the game also draws ground behind that.
namespace fusionfixes::suncasters {
    namespace {
        static_assert(sizeof(Aabb) == 24);

        using BuildMask_t = int (*)(void*, void*, const void*, const float*, const Aabb*, int, const float*, int, const void*, int);
        BuildMask_t buildMask{};
        using SeesBox_t = std::uint32_t (*)(const void*, const Vec3*, const Vec3*, std::uint32_t, float*);
        std::uintptr_t buildMaskEntry{};
        std::uintptr_t sunCall{};
        std::uintptr_t rainCall{};
        // Plugins that keep sun shadow maps for later frames need casters for more than this frame's view.
        bool mapsKept{};
        // Fusion Shaders shortens the list by itself, by default, and does not know the openings.
        bool shadersLoaded{};
        std::atomic_bool wasOn{};

        bool SwitchedOn() { return fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "bSunShadowCasters", false); }

        // One line for each time the switch goes on, at the first query that has something to leave out.
        void Report(bool on, std::size_t given, std::size_t large, std::size_t ground, std::size_t views)
        {
            if (!on)
                wasOn = false;
            else if (large != 0 && !wasOn.exchange(true))
                spdlog::info("sun shadow casters: active, {} of {} receiver boxes left out, {} ground boxes added, {} openings in view",
                    large, given, ground, views);
        }

        // The loaded cells with their ground. A cell whose ground is not there yet counts as distant land.
        void GatherGround(std::vector<Ground>& cells)
        {
            const auto* tes = RE::TES::GetSingleton();
            const auto* grid = tes && !tes->interiorCell ? tes->gridCells : nullptr;
            if (!grid)
                return;
            static REL::Relocation<RE::BSTArray<std::uint32_t>*> visible{ RE::ID::BSPreCulledObjects::PreCulledIDA };
            for (std::uint32_t x = 0; x < grid->dimension; ++x)
                for (std::uint32_t y = 0; y < grid->dimension; ++y) {
                    const auto* cell = grid->GetCell(x, y);
                    const auto* land = cell && cell->IsAttached() ? cell->cellLand : nullptr;
                    const auto* data = land ? land->loadedData : nullptr;
                    if (!data)
                        continue;
                    // The visibility files know ground by its own id, or by its cell's when it was remapped. The game keeps
                    // ground made while it runs on the list of moving objects instead.
                    const bool remapped = land->data.flags.any(RE::OBJ_LAND::LAND::kRemapped);
                    const auto id = remapped ? cell->GetFormID() : land->GetFormID();
                    const auto key = fusionframework::precombined::previs::VisibilityKey(id);
                    const bool drawn = (!remapped && id >> 24 == 0xFF) || std::ranges::any_of(*visible, [&](std::uint32_t seen) {
                        return fusionframework::precombined::previs::VisibilityKey(seen) == key;
                    });
                    cells.push_back({ data->cellX, data->cellY, data->heights, data->baseHeight, drawn });
                }
        }

        // The box list belongs to this call: another plugin may run the query on a thread of its own.
        int BuildMask(void* query, void* mask, const void* visibility, const float* direction, const Aabb* boxes, int count,
            const float* reach, int flags, const void* cameras, int cameraCount)
        {
            const auto unchanged = [&] {
                return buildMask(query, mask, visibility, direction, boxes, count, reach, flags, cameras, cameraCount);
            };
            if (reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == rainCall + 5)
                return unchanged();
            // A plugin that took over the sun's call (Fusion Shaders) decides about the large boxes itself.
            const bool own = !mapsKept && scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(sunCall), sunCall, buildMaskEntry);
            const bool on = SwitchedOn();
            const std::span given{ boxes, boxes && count > 0 ? static_cast<std::size_t>(count) : 0 };
            if ((!on && !shadersLoaded) || (!own && std::ranges::any_of(given, Large))) {
                Report(false, 0, 0, 0, 0);
                return unchanged();
            }

            thread_local std::vector<fusionframework::precombined::previs::Cone> openings;
            fusionframework::precombined::internal::OpenViews(openings);
            if (!own && openings.empty())
                return unchanged();
            auto kept = WithoutLarge(given);
            const auto large = given.size() - kept.size();
            thread_local std::vector<Ground> cells;
            cells.clear();
            if (large != 0) {
                GatherGround(cells);
                // Without loaded ground nothing stands in for the large boxes.
                if (cells.empty())
                    return unchanged();
            }
            const auto* camera = RE::Main::WorldRootCamera();
            const auto& [ahead, up, right] = camera->world.rotate.entry;
            const auto& eye = camera->world.translate;
            const auto& frustum = camera->viewFrustum;
            const View view{ { eye.x, eye.y, eye.z }, { ahead.x, ahead.y, ahead.z }, { up.x, up.y, up.z }, { right.x, right.y, right.z },
                frustum.left, frustum.right, frustum.top, frustum.bottom, reach ? *reach : 10000.0F };
            const auto small = kept.size();
            if (!cells.empty()) {
                static REL::Relocation<SeesBox_t> sees{ fusionframework::ids::SunShadowCasters::SeesBox };
                const auto* picture = static_cast<const void* const*>(visibility)[2];
                AddGround(cells, view, [&](const Aabb& box) { return sees(picture, &box.min, &box.max, 0, nullptr) != 0; }, kept);
            }
            const auto ground = kept.size() - small;
            AddViews(openings, view.eye, view.forward, view.reach, kept);
            if (static std::atomic_bool said{}; !own && !said.exchange(true))
                spdlog::info("sun shadow casters: {} openings in view added to the list of another plugin, {} boxes", openings.size(),
                    kept.size() - small - ground);
            Report(on, given.size(), large, ground, openings.size());
            return buildMask(query, mask, visibility, direction, kept.data(), static_cast<int>(kept.size()), reach, flags, cameras, cameraCount);
        }

        constexpr std::array<std::uint8_t, 14> kEntryOg{ 0x4C, 0x8B, 0xDC, 0x57, 0x48, 0x83, 0xEC, 0x70, 0x49, 0xC7, 0x43, 0xE8, 0xFE, 0xFF };
        constexpr std::array<std::uint8_t, 15> kEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x60 };
    }

    void Install()
    {
        namespace ids = fusionframework::ids::SunShadowCasters;
        const auto runtime = VerifiedRuntime("sun shadow casters");
        if (!runtime)
            return;
        const bool og = *runtime;
        buildMaskEntry = REL::Relocation<std::uintptr_t>{ ids::BuildMask }.address();
        const auto query = REL::Relocation<std::uintptr_t>{ ids::DoQuery }.address();
        sunCall = query + (og ? ids::kSunCallOg : ids::kSunCallAe);
        rainCall = query + (og ? ids::kRainCallOg : ids::kRainCallAe);
        if (!VerifySite("sun shadow casters", buildMaskEntry, og ? std::span<const std::uint8_t>{ kEntryOg } : kEntryAe))
            return;
        // The sun's call may already belong to another plugin; the rain's is how the two are told apart.
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(rainCall), rainCall, buildMaskEntry) ||
            *reinterpret_cast<const std::uint8_t*>(sunCall) != 0xE8) {
            spdlog::warn("sun shadow casters unchanged: the sun's or the rain's mask call is not where it should be");
            return;
        }
        shadersLoaded = ::GetModuleHandleW(L"F4FS.dll") != nullptr;
        mapsKept = shadersLoaded;
        for (const auto* dll : { L"FasterShadows.dll", L"DrawCallsReducer.dll" })
            mapsKept |= ::GetModuleHandleW(dll) != nullptr;
        if (!fusionframework::hooks::Install(
                fusionframework::hooks::Hook{ buildMaskEntry, reinterpret_cast<void*>(&BuildMask), reinterpret_cast<void**>(&buildMask) },
                "sun shadow casters"))
            return;
        spdlog::info("sun shadow casters: installed, switch {}{}", SwitchedOn() ? "on" : "off",
            mapsKept ? "; Fusion Shaders, Faster Shadows or Draw Calls Reducer decides, only openings are added" : "");
    }
}
