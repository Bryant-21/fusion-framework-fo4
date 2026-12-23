#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"
#include "GameIDs.h"

#include <atomic>
#include <string>

namespace fusionframework::saverefusal {
namespace {
using IsSavingAllowedFn = bool (*)(const RE::BGSSaveLoadManager*);
IsSavingAllowedFn original{};
std::atomic<const char*> lastRefusal{};
constexpr auto kMenus = "an open menu does not allow saving";

template <class Result, class... Args>
Result Call(const REL::VariantID& id, Args... args)
{
    return REL::Relocation<Result (*)(Args...)>{ id }(args...);
}

// IsSavingAllowed's checks in its own order (OG 1.10.163, AE 1.11.240), so the first that holds is the one that refused.
const char* Refusal(const RE::BGSSaveLoadManager& manager)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player) return "there is no player";
    if (!Call<bool>(ids::SaveRefusal::CheckInBorderRegion, player, static_cast<bool*>(nullptr)))
        return "the player is past the world's border";
    if (!manager.savingAllowed) return "the save manager has saving off";
    if (player->lifeState == 1 || player->lifeState == 2) return "the player is dying or dead";
    if (player->byCharGenFlag & 1) return "Game.SetInChargen turned saving off";
    if (const auto* vats = RE::VATS::GetSingleton(); vats && vats->mode.underlying()) return "VATS is open";
    if (player->boolFlags.any(RE::Actor::BOOL_FLAGS::kIsGettingOnOffMount)) return "the player is getting on or off a mount";
    // The game reads the handle through a pointer; CommonLib's wrapper passes it by value and crashes in a scene.
    const auto handle = player->GetHandle();
    if (auto* scenes = RE::BGSSynchronizedAnimationManager::GetSingleton();
        scenes && Call<bool>(RE::ID::BGSSynchronizedAnimationManager::IsReferenceInSynchronizedScene, scenes, &handle))
        return "the player is in a synchronized scene";
    if (const auto* pipboy = RE::PipboyManager::GetSingleton();
        pipboy && (pipboy->pipboyOpening || pipboy->pipboyClosing || pipboy->loweringReason.underlying()))
        return "the Pip-Boy is opening, closing or lowered";
    if (Call<bool>(ids::SaveRefusal::IsBusyActivatingTeleportDoor, player)) return "the player is going through a load door";
    if (Call<bool>(ids::SaveRefusal::GetUnderAIControl, player)) return "the player is under AI control";
    if (const auto state = static_cast<std::uint32_t>(player->interactingState); state == 1 || state == 3)
        return "the player is getting on or off furniture";
    if (auto* extra = player->extraList.get(); extra && extra->HasType(RE::EXTRA_DATA_TYPE::kPowerArmor) &&
        Call<std::uint8_t>(ids::SaveRefusal::GetPowerArmorState, extra) != 2)
        return "the player is getting in or out of power armor";
    if (!player->parentCell) return "the player is in no cell";
    if (player->parentCell->formFlags & 0x10) return "the player's cell has form flag 0x10";
    if (const auto* ui = RE::UI::GetSingleton(); ui && ui->savingDisabled) return kMenus;
    if (manager.saveLoadTasksThread.busy) return "a save or load is still running";
    return "a message box is queued";
}

std::string MenusWithoutSaving()
{
    std::string names;
    if (const auto* ui = RE::UI::GetSingleton())
        for (const auto& menu : ui->menuStack)
            if (menu && menu->menuFlags.none(RE::UI_MENU_FLAGS::kAllowSaving))
                names += (names.empty() ? "" : ", ") + std::string{ menu->menuName.c_str() };
    return names;
}

// Every save path asks it: autosaves (RequestAutoSave, timed, travel, wait), quicksaves and the pause menu's Save.
bool IsSavingAllowed(const RE::BGSSaveLoadManager* manager)
{
    const bool allowed = original(manager);
    const char* refusal = allowed ? nullptr : Refusal(*manager);
    if (lastRefusal.exchange(refusal) == refusal) return allowed;
    if (!refusal) spdlog::info("saving: allowed again");
    else if (refusal == kMenus) spdlog::warn("saving refused: {} ({})", refusal, MenusWithoutSaving());
    else spdlog::warn("saving refused: {}", refusal);
    return allowed;
}
}

void Install()
{
    constexpr auto kDisableAutoSave = "bDisableAutoSave:SaveGame";
    auto* setting = RE::INIPrefSettingCollection::GetSingleton()->GetSetting(kDisableAutoSave);
    if (!setting) setting = RE::INISettingCollection::GetSingleton()->GetSetting(kDisableAutoSave);
    if (setting && setting->GetBinary()) spdlog::warn("saving: bDisableAutoSave is on, so Fallout 4 drops every autosave");
    hooks::Install({ ids::SaveRefusal::IsSavingAllowed, reinterpret_cast<void*>(IsSavingAllowed),
                     reinterpret_cast<void**>(&original) },
                   "save refusal log");
}
}
