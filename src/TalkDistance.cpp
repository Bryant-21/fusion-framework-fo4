#include "fusionframework/Game.h"
#include "FrameworkToml.h"
#include "GameIDs.h"

#include <MinHook.h>

#include <atomic>

namespace fusionframework::talkdistance {
namespace {
using CanActivateFn = bool (*)(RE::PlayerCharacter*, RE::TESObjectREFR*);
CanActivateFn original{};
std::atomic<float> limit{};

// Perk choices at a distance (pacifying, say) keep the game's answer: only teammates get the limit.
bool CanActivateAtADistance(RE::PlayerCharacter* player, RE::TESObjectREFR* ref)
{
    if (!original(player, ref)) return false;
    const float max = limit;
    const auto* actor = ref->As<RE::Actor>();
    const bool teammate = actor && (actor->niFlags.flags & (1U << 26)) != 0;  // Actor::IsPlayerTeammate
    return max <= 0 || !teammate || player->GetPosition().GetDistance(ref->GetPosition()) <= max;
}

void InstallOnce()
{
    static const bool installed = [] {
        const auto status = MH_Initialize();
        auto* address = reinterpret_cast<void*>(REL::Relocation<std::uintptr_t>{ ids::TalkDistance::CanActivateAtADistance }.address());
        if ((status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) ||
            MH_CreateHook(address, reinterpret_cast<void*>(&CanActivateAtADistance), reinterpret_cast<void**>(&original)) != MH_OK ||
            MH_EnableHook(address) != MH_OK) {
            spdlog::error("talk distance: cannot hook CanActivateAtADistance; companions keep the game's reach");
            return false;
        }
        spdlog::info("talk distance: CanActivateAtADistance hooked");
        return true;
    }();
    (void)installed;
}
}

// Game thread. [Companions] fTalkDistance > 0 limits it; 0 hooks nothing, or lifts the limit once hooked.
void Apply()
{
    limit = static_cast<float>(FrameworkToml().Load().GetFloat("Companions", "fTalkDistance", 0.0));
    if (limit > 0) InstallOnce();
}
}
