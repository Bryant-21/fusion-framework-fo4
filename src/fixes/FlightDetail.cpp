#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "FlightDetail.h"
#include "FlightDetailRules.h"
#include "PatchRuntime.h"
#include "fusionframework/PlayerUpdate.h"

#include <atomic>

namespace fusionfixes::flightdetail {
namespace {
namespace ids = fusionframework::ids::FlightDetail;
void (*refresh)();
float* split{};
std::array<float*, 4> blocks{};
bool raiseObjects{};
std::atomic<float> share{};
std::atomic<const RE::TESWorldSpace*> raisedIn{};
std::atomic<RE::NiPoint2> raisedAt{};
std::atomic_bool reset{};

// A fast travel loads all the far land of its destination before the player's next update.
bool Stayed()
{
    const auto* tes = RE::TES::GetSingleton();
    const auto* player = RE::PlayerCharacter::GetSingleton();
    if (!tes || !player || tes->worldSpace != raisedIn.load(std::memory_order_relaxed)) return false;
    const auto from = raisedAt.load(std::memory_order_relaxed);
    return std::hypot(player->data.location.x - from.x, player->data.location.y - from.y) <= kJump;
}

// The game copies its settings here ahead of every terrain update, so nothing has to be put back and no setting changes.
void Refresh()
{
    refresh();
    const float now = Stayed() ? share.load(std::memory_order_relaxed) : 0;
    const float own = *split;
    if (now > 0) {
        *split = Split(own, now);
        if (raiseObjects)
            for (auto* block : blocks) *block = BlockDistance(*block, now);
    }
    static std::atomic<float> logged{};
    if ((now == 0 || now == 1) && logged.exchange(now) != now)
        spdlog::info("flight detail: far land split distance {:.2f}, set to {:.2f}", *split, own);
}

float Ground(RE::TES& tes, RE::TESObjectCELL& cell, const RE::NiPoint3& at)
{
    static REL::Relocation<bool (*)(RE::TES*, const RE::NiPoint3&, float&)> height{ fusionframework::ids::TerrainEdits::LandHeight };
    float ground = 0;
    if (!height(&tes, at, ground)) ground = cell.worldSpace->defaultLandHeight;
    if (!cell.HasWater()) return ground;
    const float water = cell.GetExteriorWaterHeight();
    // A cell with the flag and no level gives an enormous one.
    return water < 50000 ? std::max(ground, water) : ground;
}

void Follow(RE::PlayerCharacter* player, float seconds)
{
    static Raise raise;
    static RE::NiPoint3 last;
    auto* tes = RE::TES::GetSingleton();
    auto* cell = player->GetParentCell();
    const auto* camera = RE::PlayerCamera::GetSingleton();
    if (!tes || !cell || !camera || !camera->cameraRoot || seconds <= 0) return;
    const auto at = camera->cameraRoot->world.translate;
    const float moved = at.GetDistance(last);
    last = at;
    const bool stayed = Stayed();
    raisedAt.store({ player->data.location.x, player->data.location.y }, std::memory_order_relaxed);
    const auto* world = cell->IsExterior() ? cell->worldSpace : nullptr;
    if (reset.exchange(false) || !world || !stayed || moved > kJump) {
        raise = {};
        share.store(0, std::memory_order_relaxed);
        raisedIn.store(world, std::memory_order_relaxed);
        return;
    }
    raise.Update(at.z - Ground(*tes, *cell, at), moved / seconds, seconds);
    share.store(raise.Share(), std::memory_order_relaxed);
}
}

void Install(bool objects)
{
    constexpr auto name = "flight detail";
    if (!VerifiedRuntime(name)) return;
    // movss xmm0, [setting]
    constexpr std::array<std::uint8_t, 4> kFirst{ 0xF3, 0x0F, 0x10, 0x05 };
    const auto target = REL::Relocation<std::uintptr_t>{ ids::RefreshSettings }.address();
    if (!VerifySite(name, target, kFirst)) return;
    split = REL::Relocation<float*>{ ids::SplitDistance }.get();
    blocks = { REL::Relocation<float*>{ ids::BlockLevel0Distance }.get(), REL::Relocation<float*>{ ids::BlockLevel1Distance }.get(),
        REL::Relocation<float*>{ ids::BlockLevel2Distance }.get(), REL::Relocation<float*>{ ids::BlockMaximumDistance }.get() };
    raiseObjects = objects;
    if (!fusionframework::hooks::Install({ target, reinterpret_cast<void*>(&Refresh), reinterpret_cast<void**>(&refresh) }, name)) return;
    fusionframework::player::OnUpdate(0, &Follow);
    spdlog::info("{}: installed{}", name, objects ? ", with building blocks" : "");
}

void Reset()
{
    share = 0;
    reset = true;
}
}
