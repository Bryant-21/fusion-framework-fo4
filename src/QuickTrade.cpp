#include "fusionframework/Game.h"
#include "fusionframework/Translations.h"
#include "fusionframework/VendorRules.h"
#include "fusionframework/Vendors.h"

#include "FrameworkToml.h"
#include "GameIDs.h"
#include "Ordered.h"

#include <cstddef>
#include <mutex>

// FO4 already has FO76's second activate prompt: a perk's Activate choice turns the rollover into E) default, R) choice
// (the TwoButtonRollover context maps SecondaryActivate to ReadyWeapon's keys). Its ActivateChoiceListener rebuilds that
// list on every crosshair change; quick trade appends one Trade choice there and answers its release itself.
namespace fusionframework::vendors::quicktrade {
namespace {
// The slots of a BGSEntryPointFunctionDataActivateChoice the listener reads: the label (PopulateData) and the spell
// (OnButtonRelease, which never sees this one).
struct Choice {
    std::byte head[0x18]{};
    RE::BSFixedStringCS label;
    void* spell{};
};
static_assert(offsetof(Choice, label) == 0x18 && offsetof(Choice, spell) == 0x20);

// ActivateChoiceListener, the same on 1.10.163 and 1.11.221/240: a BSTSmallArray<choice*, 4> and the replace-default flag.
struct Listener {
    void* vtable;
    std::uint32_t refCount, pad0;
    std::uint32_t header;  // capacity, 0x80000000 while the items are inline
    std::uint32_t pad1;
    Choice* items[4];      // inline, or items[0] is the heap block
    std::uint32_t size;
    std::uint32_t pad2;
    float replacesDefault;
};
static_assert(offsetof(Listener, header) == 0x10 && offsetof(Listener, items) == 0x18 && offsetof(Listener, size) == 0x38 &&
              offsetof(Listener, replacesDefault) == 0x40);
constexpr std::uint32_t kInline = 0x80000000;

struct PickRefUpdate {
    RE::ObjectRefHandle ref;
};

Choice trade;
detail::Ordered<QuickTradeHandler> handlers;
std::once_flag installed;
bool vendorTrade{};
RE::ObjectRefHandle offered;  // main thread
void (*originalUpdate)(Listener*, const PickRefUpdate&){};
void (*originalRelease)(Listener*, std::uint32_t){};

Choice* const* Items(const Listener& listener)
{
    return (listener.header & kInline) ? listener.items : reinterpret_cast<Choice* const*>(listener.items[0]);
}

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
        return offersServices(ref.As<RE::Actor>());
    };
    decision.offer = quicktrade::Decide(Read(ref, listedChoices), vendorTrade, claim, vendor);
    return decision;
}

void UpdatePickRef(Listener* listener, const PickRefUpdate& pick)
{
    originalUpdate(listener, pick);
    offered = {};
    const auto ref = pick.ref.get();
    // The engine reset the list before rebuilding it; anything but an empty inline list stays the engine's.
    if (!ref || listener->header != kInline || Evaluate(*ref, listener->size).offer == Offer::kNone) return;
    listener->items[0] = &trade;
    listener->header = kInline | 1;
    listener->size = 1;
    offered = pick.ref;
}

void OnButtonRelease(Listener* listener, std::uint32_t button)
{
    const auto slot = ChoiceSlot(button, listener->replacesDefault != 0.0F);
    if (!slot || *slot >= listener->size || Items(*listener)[*slot] != &trade) return originalRelease(listener, button);
    const auto ref = offered.get();
    if (!ref) return;
    // Asked again: the vendor may have turned hostile or closed shop since the crosshair reached it.
    const auto decision = Evaluate(*ref, 0);
    if (decision.offer == Offer::kClaimed) {
        decision.handler.open(*ref);
    } else if (decision.offer == Offer::kBarter) {
        static REL::Relocation<void (*)(RE::Actor*)> openBarter{ ids::QuickTrade::OpenBarterMenu };
        openBarter(ref->As<RE::Actor>());
    }
}

void InstallOnce()
{
    std::call_once(installed, [] {
        vendorTrade = FrameworkToml().Load().GetBool("QuickTrade", "bEnabled", true);
        // The companion command menu's own key; Scaleform would draw an untranslated $ key in the HUD's font aliases.
        const auto label = translations::Translate("$TRADE");
        trade.label = label.starts_with('$') ? "Trade" : label;
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::ActivateChoiceListener[0] };
        originalUpdate = reinterpret_cast<decltype(originalUpdate)>(table.write_vfunc(1, UpdatePickRef));
        originalRelease = reinterpret_cast<decltype(originalRelease)>(table.write_vfunc(3, OnButtonRelease));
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
