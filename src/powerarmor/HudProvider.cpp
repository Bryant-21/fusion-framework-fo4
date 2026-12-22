#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "HudProvider.h"
#include "PlacementPrompts.h"

#include "fusionframework/FormLookup.h"
#include "../tes/fusionhud/Provider.h"

namespace fusionframework::powerarmor::hudprovider {
namespace {
constexpr std::uint32_t   kChassisID{ 0x000805 };
const FUSIONHUD_Api*      host{};
const RE::TESObjectARMO*  chassis{};
} // namespace

void Register()
{
    chassis = fusionframework::forms::LookupForm<RE::TESObjectARMO>(kChassisID, "FusionFramework.esl");
    host = fusionhud::FindHost();
    if (!host) {
        spdlog::error("Fusion HUD (FusionHUD.dll) is not loaded: placement prompts show as a corner message.");
        return;
    }
    FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "B21_PowerArmor";
    provider.priority = 100;
    provider.advance = [](void*, const FUSIONHUD_Tick*, FUSIONHUD_Overlays* out) { placementhud::Claim(out); };
    provider.pipboyItem = [](void*, const void* object, FUSIONHUD_PipboyItem* out) {
        if (chassis && object == chassis) fusionhud::Claim(out, FUSIONHUD_PIPBOY_ITEM_POWER_ARMOR, &FUSIONHUD_PipboyItem::powerArmor, 1);
    };
    if (host->registerProvider(&provider)) {
        placementhud::SetHosted();
        spdlog::info("Fusion HUD: B21_PowerArmor provider registered");
    } else spdlog::error("Fusion HUD refused the B21_PowerArmor provider");
}

} // namespace fusionframework::powerarmor::hudprovider
