#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/LeftHand.h"
#include "fusionframework/LeftHandRules.h"
#include "fusionframework/Translations.h"
#include "fusionhud/Provider.h"

#include <cstddef>
#include <string>
#include <string_view>

// The one Set Offhand hint on the Pip-Boy's bar and the favorites wheel's Left Hand, for every mod with an offhand rule
// (B21_DualWield's guns, Northern Fables' swords and shields). Spells have no inventory row: Northern Fables' MAGIC tab
// designates them through lefthand::Designate.
namespace fusionframework::lefthand {
std::string KeyCap();
void PressPipboyOffhand();
std::string OffhandLabel(const RE::TESForm* item);
// OffhandPipboy.cpp, without Fusion HUD.
void InstallStockPipboy();
const RE::TESForm* StockSelection();
namespace {

const FUSIONHUD_Api* hud{};
std::string keyCap, label;  // UI thread

const RE::TESForm* Selected()
{
    if (!hud) return StockSelection();
    FUSIONHUD_PipboySelection row{};
    row.size = sizeof(row);
    if (!hud->pipboySelection(&row)) return nullptr;
    const auto* item = static_cast<const RE::TESForm*>(row.object);
    return Takes(item) ? item : nullptr;
}

const RE::TESForm* Held()
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    return player ? Equipped(*player, kLeftIndex).object : nullptr;
}

void PipboyHints(void*, FUSIONHUD_PipboyHotkeySink* sink)
{
    const auto* item = Selected();
    if (!item) return;
    if (keyCap.empty()) keyCap = KeyCap();
    FUSIONHUD_PipboyHotkey hint{};
    hint.size = sizeof(hint);
    hint.id = "offhand";
    hint.key = keyCap.c_str();
    label = OffhandLabel(item);
    hint.label = label.c_str();
    hint.enabled = 1;
    // Any page, with a pad button too (L3 asked for; Fusion HUD gives a free one). The key is read by LeftHand.cpp.
    hint.flags = FUSIONHUD_HOTKEY_PAD;
    hint.gamepad = 0x10040;
    sink->add(sink->host, &hint);
}

void PipboyHintPressed(void*, const char*)
{
    PressPipboyOffhand();
}

void FavoritesSlot(void*, const FUSIONHUD_FavoritesSubject* subject, FUSIONHUD_FavoritesSlot* out)
{
    const auto* item = static_cast<const RE::TESForm*>(subject->object);
    if (out->size < offsetof(FUSIONHUD_FavoritesSlot, leftHand) + sizeof(out->leftHand) || !item || (item != Held() && !Takes(item))) return;
    out->leftHand = 1;
    out->set |= FUSIONHUD_FAVORITES_LEFT_HAND;
}

void FavoritesAction(void*, const FUSIONHUD_FavoritesSubject* subject, const char* action)
{
    const auto* item = static_cast<const RE::TESForm*>(subject->object);
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (std::string_view(action) != "leftHand" || !item || !player) return;
    if (item == Held()) return Unequip(*player);
    Designate(item);
}

}  // namespace

std::string OffhandLabel(const RE::TESForm* item)
{
    using translations::Text;
    return PressClears(item == Offhand(), item == Held()) ? Text("Offhand (set)") : Text("Set Offhand");
}

void PressPipboyOffhand()
{
    if (const auto* item = Selected()) F4SE::GetTaskInterface()->AddTask([item] { Designate(item); });
}

void RegisterOffhandHud()
{
    if (!(hud = fusionhud::FindHost())) return InstallStockPipboy();
    static FUSIONHUD_Provider provider{};
    provider.size = sizeof(provider);
    provider.name = "FusionFramework.offhand";
    provider.pipboyHotkeys = &PipboyHints;
    provider.pipboyHotkey = &PipboyHintPressed;
    provider.favoritesSlot = &FavoritesSlot;
    provider.favoritesAction = &FavoritesAction;
    if (!hud->registerProvider(&provider)) {
        hud = nullptr;
        spdlog::warn("left hand: Fusion HUD rejected the Set Offhand hint");
        return InstallStockPipboy();
    }
    spdlog::info("left hand: Set Offhand hint and favorites Left Hand registered with Fusion HUD");
}
}  // namespace fusionframework::lefthand
