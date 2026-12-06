#include "fusionframework/Game.h"
#include "fusionframework/ActivateChoices.h"
#include "fusionframework/VendorRules.h"

#include "Ordered.h"

#include <cstddef>
#include <mutex>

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
    // The engine reset the list before rebuilding it; anything but an empty inline list stays the engine's.
    if (!ref || listener->header != kInline) return;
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
}

void OnButtonRelease(Listener* listener, std::uint32_t button)
{
    const auto slot = vendors::quicktrade::ChoiceSlot(button, listener->replacesDefault != 0.0F);
    if (!slot || *slot >= listener->size || Items(*listener)[*slot] != &shown) return originalRelease(listener, button);
    if (const auto ref = offered.get()) offering.chosen(*ref);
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
        spdlog::info("activate choices: listener hooked");
    });
    return hooked;
}
}
