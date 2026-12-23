#include "fusionframework/Game.h"
#include "fusionframework/ActivateChoices.h"
#include "fusionframework/Translations.h"
#include "fusionframework/VendorRules.h"
#include "fusionframework/Vendors.h"

#include "FrameworkToml.h"
#include "GameIDs.h"
#include "Ordered.h"

#include <mutex>
#include <string>

namespace fusionframework::vendors::quicktrade {
namespace {
std::string tradeLabel;
detail::Ordered<QuickTradeHandler> handlers;
std::once_flag installed;
bool vendorTrade{};

Target Read(RE::TESObjectREFR& ref, std::uint32_t listedChoices)
{
    auto* player = RE::PlayerCharacter::GetSingleton();
    Target target{.commanding = player && static_cast<bool>(player->actorDoingPlayerCommand.get()), .listedChoices = listedChoices};
    if (auto* actor = ref.As<RE::Actor>()) {
        target.actor = true;
        target.lifeState = actor->lifeState;
        target.hostile = player && actor->GetHostileToActor(player);
        target.inCombat = actor->IsInCombat();
        target.inScene = actor->GetCurrentScene() != nullptr;
        target.teammate = (actor->niFlags.flags & (1u << 26)) != 0;  // Actor::IsPlayerTeammate
    }
    return target;
}

struct Decision {
    Offer offer{};
    QuickTradeHandler handler{};
};

Decision Evaluate(RE::TESObjectREFR& ref, std::uint32_t listedChoices)
{
    Decision decision;
    const auto claim = [&] {
        auto answer = QuickTradeClaim::kNone;
        handlers.ForEach([&](const QuickTradeHandler& handler) {
            if (answer != QuickTradeClaim::kNone) return;
            answer = handler.claim(ref);
            decision.handler = handler;
        });
        return answer;
    };
    const auto vendor = [&] {
        static REL::Relocation<bool (*)(RE::Actor*)> offersServices{ ids::QuickTrade::CalculateOffersServices };
        // A caravan's pack brahmin is in its trader's vendor faction; its race has no "Allow PC Dialogue".
        constexpr std::int32_t kAllowPCDialogue = 1 << 21;
        auto* actor = ref.As<RE::Actor>();
        return actor->race && (actor->race->data.flags & kAllowPCDialogue) && offersServices(actor);
    };
    decision.offer = quicktrade::Decide(Read(ref, listedChoices), vendorTrade, claim, vendor);
    return decision;
}

std::string_view OfferTrade(RE::TESObjectREFR& ref, std::uint32_t listedChoices, RE::ObjectRefHandle&)
{
    return Evaluate(ref, listedChoices).offer == Offer::kNone ? std::string_view{} : tradeLabel;
}

void Trade(RE::TESObjectREFR& ref)
{
    // Asked again: the vendor may have turned hostile or closed shop since the crosshair reached it.
    const auto decision = Evaluate(ref, 0);
    if (decision.offer == Offer::kClaimed) {
        decision.handler.open(ref);
    } else if (decision.offer == Offer::kBarter) {
        static REL::Relocation<void (*)(RE::Actor*)> openBarter{ ids::QuickTrade::OpenBarterMenu };
        openBarter(ref.As<RE::Actor>());
    }
}

void InstallOnce()
{
    std::call_once(installed, [] {
        vendorTrade = FrameworkToml().Load().GetBool("QuickTrade", "bEnabled", true);
        // The companion command menu's own key; Scaleform would draw an untranslated $ key in the HUD's font aliases.
        const auto label = translations::Translate("$TRADE");
        tradeLabel = label.starts_with('$') ? "Trade" : label;
        // Ahead of B21_Vehicles' R) Vehicle (100): a vendor is never a vehicle.
        if (!activatechoices::AddProvider(0, { &OfferTrade, &Trade })) {
            spdlog::error("quick trade: activate choice hooks failed; no R) Trade");
            return;
        }
        spdlog::info("quick trade: activate choices extended (vendors {}, label '{}')", vendorTrade ? "on" : "off", label);
    });
}
}

void Install()
{
    if (FrameworkToml().Load().GetBool("QuickTrade", "bEnabled", true)) InstallOnce();
    else spdlog::info("quick trade: off ([QuickTrade] bEnabled)");
}
}

namespace fusionframework::vendors {
bool AddQuickTradeHandler(std::int32_t order, QuickTradeHandler handler)
{
    if (!handler.claim || !handler.open) return false;
    quicktrade::handlers.Add(order, handler);
    quicktrade::InstallOnce();
    return true;
}
}
