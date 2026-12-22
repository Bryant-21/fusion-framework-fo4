#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/WorldLimits.h"
#include "FrameworkToml.h"
#include "GameIDs.h"
#include "terrain/TerrainEdits.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <optional>
#include <vector>

namespace fusionframework::worldlimits {
namespace {
constexpr const char* kSection = "WorldLimits";
constexpr const char* KeyOf(Limit limit) { return limit == Limit::Height ? "bDisableHeightLimits" : "bDisableBorders"; }

std::atomic<bool> heightOff{ false };
// The game's own value, kept the first time the switch changes it, so turning the switch back restores the INI's.
std::optional<bool> bordersAtLaunch;

using WarpFn = bool (*)(void*, const RE::hknpBSWorld*, RE::hknpBodyId, void*);
WarpFn originalWarp{};

std::mutex exemptionsLock;
std::vector<WarpExemption> exemptions;

bool Exempt(const RE::hknpBSWorld* world, std::uint32_t body)
{
    const std::scoped_lock lock{ exemptionsLock };
    for (const auto exempt : exemptions)
        if (exempt(world, body)) return true;
    return false;
}

// Outdoors the bound's top is 200 m over the highest loaded land; a body above it, still over the loaded cells, keeps
// its place with the switch on or when a plugin exempts it. Past the loaded cells, below the bound and indoors the game
// still warps it: nothing there has collision.
bool Warp(void* bound, const RE::hknpBSWorld* world, RE::hknpBodyId id, void* warped)
{
    if (world && !RE::TES::GetSingleton()->interiorCell &&
        id.m_value < static_cast<std::uint32_t>(world->m_bodyManager.m_bodies.size())) {
        RE::hkAabb box;
        std::memcpy(&box, static_cast<const std::byte*>(bound) + ids::WorldLimits::kBoundAabb, sizeof(box));
        const auto& body = world->m_bodyManager.m_bodies[id.m_value];
        if (terrain::InPassage(body)) return false;
        const auto* f = reinterpret_cast<const float*>(&body.m_transform);
        if (f[14] > box.max.z && f[12] >= box.min.x && f[12] <= box.max.x && f[13] >= box.min.y && f[13] <= box.max.y &&
            (heightOff.load(std::memory_order_relaxed) || Exempt(world, id.m_value)))
            return false;
    }
    return originalWarp(bound, world, id, warped);
}

void ApplyBorders(bool off)
{
    if (!off && !bordersAtLaunch) return;
    auto* setting = RE::GetINISetting("bBorderRegionsEnabled:General");
    if (!setting) {
        spdlog::error("world limits: no bBorderRegionsEnabled setting; borders stay as they are");
        return;
    }
    if (!bordersAtLaunch) bordersAtLaunch = setting->GetBinary();
    setting->SetBinary(off ? false : *bordersAtLaunch);
}
}

// Game thread.
void Apply()
{
    const auto toml = FrameworkToml().LoadShared();
    heightOff.store(toml->GetBool(kSection, KeyOf(Limit::Height), false), std::memory_order_relaxed);
    ApplyBorders(toml->GetBool(kSection, KeyOf(Limit::Borders), false));
}

void Install()
{
    if (!hooks::Install(hooks::Hook{ ids::WorldLimits::WarpPhysicsBody, reinterpret_cast<void*>(&Warp),
                                     reinterpret_cast<void**>(&originalWarp) },
            "world limits: height"))
        spdlog::error("world limits: height limits stay on, and no plugin's bodies are spared");
    else
        terrain::Publish();
}

void Refresh()
{
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask([] { Apply(); });
}
}

extern "C" __declspec(dllexport) bool FusionFramework_WorldLimitOff(std::uint32_t limit)
{
    using namespace fusionframework::worldlimits;
    return limit <= 1 && fusionframework::FrameworkToml().LoadShared()->GetBool(kSection, KeyOf(static_cast<Limit>(limit)), false);
}

extern "C" __declspec(dllexport) bool FusionFramework_SetWorldLimitOff(std::uint32_t limit, bool off)
{
    using namespace fusionframework::worldlimits;
    if (limit > 1) return false;
    const bool saved = fusionframework::FrameworkToml().Update(
        [&](fusionframework::config::Document& d) { d.Set(kSection, KeyOf(static_cast<Limit>(limit)), off); });
    if (saved) Refresh();
    return saved;
}

extern "C" __declspec(dllexport) bool FusionFramework_AddWarpExemption(fusionframework::worldlimits::WarpExemption exempt)
{
    using namespace fusionframework::worldlimits;
    if (!exempt) return false;
    const std::scoped_lock lock{ exemptionsLock };
    exemptions.push_back(exempt);
    return true;
}
