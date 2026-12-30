#include "fusionframework/Game.h"

#include "ForeignClothes.h"

#include <RE/T/TESObjectARMO.h>

// Skyrim's people call the player naked unless something they wear has Skyrim's own keyword for a cuirass or for body
// clothes. Nothing from another game has either, so those clothes get the second one, which nothing else asks for.
namespace fusionfixes::foreignclothes {
void Install()
{
    if (!RE::TESForm::GetFormByEditorID("WICommentNaked")) return;
    auto* clothingBody = RE::TESForm::GetFormByID<RE::BGSKeyword>(0x0A8657);
    if (!clothingBody) return;
    constexpr std::uint32_t kBodySlots = 1u << 3 | 1u << 6 | 1u << 11;  // whole body, torso under armor, torso armor
    constexpr std::uint32_t kNotPlayable = 1u << 2;                          // record flag: skins and people-only gear
    std::size_t marked = 0;
    for (auto* armor : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::TESObjectARMO>()) {
        if (!armor || (armor->formFlags & kNotPlayable) || !(armor->bipedModelData.bipedObjectSlots & kBodySlots) || armor->HasKeyword(clothingBody)) continue;
        armor->AddKeyword(clothingBody);
        ++marked;
    }
    spdlog::info("clothes of other games: {} count as clothes in Skyrim", marked);
}
}
