#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "BoughtDisplayItems.h"

#include <RE/P/PlayerCharacter.h>
#include <RE/U/UI.h>

// A vendor also sells what lies in the shop and belongs to the vendor's faction. The sale takes the owner off the object and
// lets the player pick it up. An object without an owner counts as the shop cell's, so in a cell with an owner the player
// steals what they just paid for.
namespace fusionfixes::boughtdisplayitems {
namespace {
constexpr std::size_t kPickUpObject = 0xEC;
using PickUpObjectFn = void (*)(RE::PlayerCharacter*, RE::TESObjectREFR*, std::int32_t, bool);
PickUpObjectFn originalPickUpObject{};

void PickUpObject(RE::PlayerCharacter* player, RE::TESObjectREFR* object, std::int32_t count, bool sounds)
{
    static const RE::BSFixedString barter{ "BarterMenu" };
    auto* ui = RE::UI::GetSingleton();
    if (object && object->extraList && !object->extraList->HasType(RE::EXTRA_DATA_TYPE::kOwnership) && ui && ui->GetMenuOpen(barter)) {
        using SetOwnershipFn = void (*)(RE::ExtraDataList*, RE::TESForm*, bool);
        static REL::Relocation<SetOwnershipFn> setOwnership{ fusionframework::ids::BoughtDisplayItems::SetOwnership };
        setOwnership(object->extraList.get(), player->GetNPC(), false);
        spdlog::info("vendor display: {:08X} was bought, not stolen", object->GetFormID());
    }
    originalPickUpObject(player, object, count, sounds);
}
}

void Install()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::PlayerCharacter[0] };
    originalPickUpObject = reinterpret_cast<const PickUpObjectFn*>(table.address())[kPickUpObject];
    table.write_vfunc(kPickUpObject, &PickUpObject);
}
}
