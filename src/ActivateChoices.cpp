#include "fusionframework/Game.h"
#include "fusionframework/ActivateChoices.h"
#include "fusionframework/VendorRules.h"

#include "GameIDs.h"
#include "Ordered.h"
#include "fixes/ScaleformFirstInit.h"

#include <cstddef>
#include <mutex>
#include <utility>

namespace fusionframework::activatechoices {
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

detail::Ordered<Provider> providers;
std::once_flag installed;
bool hooked{};
// Main thread: the one choice listed, whose label is the offering provider's.
Choice shown;
Provider offering{};
RE::ObjectRefHandle offered;
void (*originalUpdate)(Listener*, const PickRefUpdate&){};
void (*originalRelease)(Listener*, std::uint32_t){};

Choice* const* Items(const Listener& listener)
{
    return (listener.header & kInline) ? listener.items : reinterpret_cast<Choice* const*>(listener.items[0]);
}

void UpdatePickRef(Listener* listener, const PickRefUpdate& pick)
{
    originalUpdate(listener, pick);
    offered = {};
    const auto ref = pick.ref.get();
    // A list on the heap stays the engine's: taking its place would leak it.
    if (!ref || !(listener->header & kInline)) return;
    std::string_view label;
    providers.ForEach([&](const Provider& provider) {
        if (!label.empty()) return;
        RE::ObjectRefHandle target = pick.ref;
        label = provider.offer(*ref, listener->size, target);
        if (label.empty()) return;
        offering = provider;
        offered = target;
    });
    if (label.empty()) return;
    shown.label = label;
    listener->items[0] = &shown;
    listener->header = kInline | 1;
    listener->size = 1;
    listener->replacesDefault = 0.0F;
}

void OnButtonRelease(Listener* listener, std::uint32_t button)
{
    const auto slot = vendors::quicktrade::ChoiceSlot(button, listener->replacesDefault != 0.0F);
    if (!slot || *slot >= listener->size || Items(*listener)[*slot] != &shown) return originalRelease(listener, button);
    if (const auto ref = offered.get()) offering.chosen(*ref);
}

// The control map links quick loot's choice input (QuickContainerPerk) to Jump, so the player could not jump while a
// choice is listed. Follow VATS instead, or Jump still for a player who has VATS on no key.
void LinkChoice()
{
    using Context = RE::UserEvents::INPUT_CONTEXT_ID;
    using Device = RE::INPUT_DEVICE;
    auto* controls = RE::ControlMap::GetSingleton();
    auto* perk = controls ? controls->controlMaps[std::to_underlying(Context::kQuickContainerMenuPerk)] : nullptr;
    if (!perk) return;
    const auto bound = [&](Device device) { return controls->GetMappedKey("VATS", device) != RE::ControlMap::kInvalid; };
    for (auto& link : controls->linkedMappings) {
        // A custom control map that links it elsewhere keeps its own key.
        if (link.linkedMappingContext.get() != Context::kQuickContainerMenuPerk || link.linkedMappingName != "QuickContainerPerk" ||
            (link.linkFromName != "Jump" && link.linkFromName != "VATS")) continue;
        const auto device = link.device.get();
        // Keyboard and mouse are one: a control sits on either.
        const char* from = (device == Device::kGamepad ? bound(device) : bound(Device::kKeyboard) || bound(Device::kMouse)) ? "VATS" : "Jump";
        link.linkFromName = from;
        for (auto& mapping : perk->deviceMappings[std::to_underlying(device)])
            if (mapping.eventID == link.linkedMappingName)
                mapping.inputKey = static_cast<std::int32_t>(controls->GetMappedKey(from, device));
    }
}

using ButtonsFn = void (*)(const RE::BSFixedString&, RE::BSFixedStringCS&, RE::BSFixedStringCS&);
ButtonsFn originalButtons{};

// Runs as the HUD is built and after every remap, "reset to defaults" (which reloads the control map's links) included.
void ChoiceHintButtons(const RE::BSFixedString&, RE::BSFixedStringCS& key, RE::BSFixedStringCS& pad)
{
    LinkChoice();
    // The caller passes the strings Transfer's keys are still in, and a control on no key leaves them there.
    key = "";
    pad = "";
    originalButtons("QuickContainerPerk", key, pad);
}

void InstallChoiceKey()
{
    const auto site = REL::Relocation<std::uintptr_t>{ ids::ActivateChoices::RefreshQuickLootHints }.address() +
                      ids::ActivateChoices::ChoiceHintCall.offset();
    const auto target = REL::Relocation<std::uintptr_t>{ ids::ActivateChoices::GetAllButtonsForUserEvent }.address();
    if (!fusionfixes::scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
        spdlog::warn("activate choices: the quick-loot hint code differs; its third choice stays on Jump");
        return;
    }
    static REL::Trampoline trampoline{ "FusionFramework_ActivateChoices" };
    trampoline.create(16);
    originalButtons = reinterpret_cast<ButtonsFn>(target);
    trampoline.write_call<5>(site, &ChoiceHintButtons);
}
}

bool AddProvider(std::int32_t order, Provider provider)
{
    if (!provider.offer || !provider.chosen) return false;
    providers.Add(order, provider);
    std::call_once(installed, [] {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::ActivateChoiceListener[0] };
        // write_vfunc publishes the slot before it returns the original: the HUD can call it in between.
        const auto* slots = reinterpret_cast<const std::uintptr_t*>(table.address());
        originalUpdate = reinterpret_cast<decltype(originalUpdate)>(slots[1]);
        originalRelease = reinterpret_cast<decltype(originalRelease)>(slots[3]);
        table.write_vfunc(1, UpdatePickRef);
        table.write_vfunc(3, OnButtonRelease);
        hooked = originalUpdate && originalRelease;
        InstallChoiceKey();
        spdlog::info("activate choices: listener hooked");
    });
    return hooked;
}
}
