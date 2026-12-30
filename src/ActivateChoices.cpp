#include "fusionframework/Game.h"
#include "fusionframework/ActivateChoices.h"
#include "fusionframework/Translations.h"
#include "fusionframework/VendorRules.h"
#include "fusionui/Keybindings.h"

#include "GameIDs.h"
#include "Ordered.h"
#include "SecondPrompt.h"
#include "SecondPromptRules.h"
#include "fixes/ScaleformFirstInit.h"
#include "game/McmRuntime.h"

#include <algorithm>
#include <cstddef>
#include <memory>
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

using ButtonsFn = void (*)(const RE::BSFixedString&, RE::BSFixedStringCS&, RE::BSFixedStringCS&);
ButtonsFn originalButtons{};
constexpr const char* kChoice = "QuickContainerPerk";
constexpr const char* kSecond = "SecondaryActivate";
constexpr const char* kReload = "ReadyWeapon";

// A custom control map (F4SE reads Data/F4SE/CustomControlMap.txt) may leave the choice out: it would have no key at all.
void AddMissingChoice(RE::ControlMap& controls, RE::UserEvents::INPUT_CONTEXT_ID context, const char* choice, const char* from)
{
    using Context = RE::UserEvents::INPUT_CONTEXT_ID;
    using Flag = RE::UserEvents::USER_EVENT_FLAG;
    for (const auto device : {RE::INPUT_DEVICE::kKeyboard, RE::INPUT_DEVICE::kMouse, RE::INPUT_DEVICE::kGamepad}) {
        auto& mappings = controls.controlMaps[std::to_underlying(context)]->deviceMappings[std::to_underlying(device)];
        if (std::ranges::any_of(mappings, [&](const auto& mapping) { return mapping.eventID == choice; })) continue;
        RE::ControlMap::UserEventMapping mapping{};
        mapping.eventID = choice;
        mapping.inputKey = RE::ControlMap::kInvalid;
        mapping.linked = true;
        mapping.userEventGroupFlag.set(Flag::kActivate, Flag::kMenu);
        mappings.push_back(mapping);
        controls.linkedMappings.push_back({choice, context, device, Context::kMainGameplay, from});
    }
}

// The control map links quick loot's choice input (QuickContainerPerk) to Jump, so the player could not jump while a
// choice is listed. Follow VATS instead, or Jump still for a player who has VATS on no key, or on one the game has no
// name for: the hint would show none.
void LinkChoice()
{
    using Context = RE::UserEvents::INPUT_CONTEXT_ID;
    using Device = RE::INPUT_DEVICE;
    auto* controls = RE::ControlMap::GetSingleton();
    if (!controls) return;
    auto*& perk = controls->controlMaps[std::to_underlying(Context::kQuickContainerMenuPerk)];
    // The choice's line is its context's only one: a control map without it has no such context. The game frees it (its own heap).
    if (!perk) perk = std::construct_at(RE::malloc<RE::ControlMap::InputContext>());
    AddMissingChoice(*controls, Context::kQuickContainerMenuPerk, kChoice, "Jump");
    // Keyboard and mouse are one: a control sits on either.
    RE::BSFixedStringCS key, pad;
    originalButtons("VATS", key, pad);
    // A pad that is not plugged in may name nothing, so its key decides.
    const bool onKey = !key.empty(), onPad = controls->GetMappedKey("VATS", Device::kGamepad) != RE::ControlMap::kInvalid;
    for (auto& link : controls->linkedMappings) {
        // A custom control map that links it elsewhere keeps its own key.
        if (link.linkedMappingContext.get() != Context::kQuickContainerMenuPerk || link.linkedMappingName != kChoice ||
            (link.linkFromName != "Jump" && link.linkFromName != "VATS")) continue;
        const auto device = link.device.get();
        const char* from = (device == Device::kGamepad ? onPad : onKey) ? "VATS" : "Jump";
        link.linkFromName = from;
        for (auto& mapping : perk->deviceMappings[std::to_underlying(device)])
            if (mapping.eventID == link.linkedMappingName)
                mapping.inputKey = static_cast<std::int32_t>(controls->GetMappedKey(from, device));
    }
}

// Runs as the HUD is built and after every remap, "reset to defaults" (which reloads the control map's links) included.
void ChoiceHintButtons(const RE::BSFixedString&, RE::BSFixedStringCS& key, RE::BSFixedStringCS& pad)
{
    LinkChoice();
    // The caller passes the strings Transfer's keys are still in, and a control on no key leaves them there.
    key = "";
    pad = "";
    originalButtons(kChoice, key, pad);
}

PromptKeys ChosenKeys()
{
    const auto code = [](const char* id) { return fusionui::keys::CurrentHotkey(kHotkeyProvider, id).first; };
    return KeysOf(code(kSecondPromptKey), code(kSecondPromptPad), [](int key) { return fusionui::keys::GamepadButtonCode(key) & 0xFFFF; });
}

// While a choice is listed the game puts an input context of its own over the gameplay one, where SecondaryActivate has
// ReadyWeapon's key. On another key there, Reload's falls through to a reload.
void LinkSecondPrompt()
{
    using Context = RE::UserEvents::INPUT_CONTEXT_ID;
    auto* controls = RE::ControlMap::GetSingleton();
    if (!controls || !controls->controlMaps[std::to_underlying(Context::kTwoButtonRollover)]) return;
    const auto keys = ChosenKeys();
    if (keys != PromptKeys{}) AddMissingChoice(*controls, Context::kTwoButtonRollover, kSecond, kReload);
    for (auto& link : controls->linkedMappings) {
        if (link.linkedMappingName != kSecond) continue;
        auto* context = controls->controlMaps[std::to_underlying(link.linkedMappingContext.get())];
        const auto device = std::to_underlying(link.device.get());
        if (!context || device < 0 || device >= static_cast<int>(keys.device.size())) continue;
        auto& mappings = context->deviceMappings[device];
        for (auto& mapping : mappings)
            if (mapping.eventID == kSecond)
                mapping.inputKey = keys.Follows(device)
                    ? static_cast<std::int32_t>(controls->GetMappedKey(link.linkFromName, link.device.get(), link.linkFromContext.get()))
                    : keys.device[device];
        // The game finds a press's mapping by binary search.
        std::ranges::sort(mappings, {}, &RE::ControlMap::UserEventMapping::inputKey);
    }
}

// Runs as the HUD is built and after every remap, like ChoiceHintButtons.
void SecondHintButtons(const RE::BSFixedString& event, RE::BSFixedStringCS& key, RE::BSFixedStringCS& pad)
{
    LinkSecondPrompt();
    originalButtons(event, key, pad);
    const auto keys = ChosenKeys();
    RE::BSFixedStringCS ownKey, ownPad;
    originalButtons(kSecond, ownKey, ownPad);
    if (!keys.Follows(0)) key = ownKey;
    if (!keys.Follows(2)) pad = ownPad;
}

// The game's own remap marks the rollover this way, and its next update reads the keys again.
void RefreshRolloverHints()
{
    constexpr std::size_t kControlsRemapped = 0x57A;  // HUDRollover, the same on 1.10.163, 1.10.984 and 1.11.x
    const auto* ui = RE::UI::GetSingleton();
    const auto menu = ui ? ui->GetMenu<RE::HUDMenu>() : nullptr;
    if (!menu) return;
    static const REL::Relocation<std::uintptr_t> rollover{ RE::VTABLE::HUDRollover[0] };
    for (const auto& object : menu->hudObjects)
        if (auto* bytes = reinterpret_cast<std::byte*>(object.get()); bytes && *reinterpret_cast<std::uintptr_t*>(bytes) == rollover.address())
            bytes[kControlsRemapped] = std::byte{ 1 };
}

detail::Ordered<bool (*)(RE::TESObjectREFR&)> readyWeaponPrompts;

// The listener hears of a new pick, not of a lost one.
RE::NiPointer<RE::TESObjectREFR> ActivatePick()
{
    static REL::Relocation<void**> caster{ ids::ActivateChoices::ViewCaster };
    static REL::Relocation<RE::ObjectRefHandle* (*)(void*, RE::ObjectRefHandle*)> pick{ ids::ActivateChoices::QActivatePickRef };
    if (!*caster) return {};
    RE::ObjectRefHandle handle;
    return pick(*caster, &handle)->get();
}

bool AnsweredByReadyWeapon()
{
    const auto ref = ActivatePick();
    if (!ref || !fusionui::game::McmRuntime::HotkeysAllowed()) return false;
    const auto* base = ref->GetObjectReference();
    bool answers = base && base->Is(RE::ENUM_FORM_ID::kNOTE);
    readyWeaponPrompts.ForEach([&](auto prompt) { answers = answers || prompt(*ref); });
    return answers;
}

// The game plays a holotape, and Fusion HUD eats, on the ReadyWeapon control itself: no choice is listed and no context
// pushed. Over one of those the prompt's own key becomes that control for the press.
void HandOnPromptKey(RE::ButtonEvent& button)
{
    static bool answering{};
    if (!IsPromptKey(ChosenKeys(), static_cast<std::size_t>(std::to_underlying(button.device.get())), button.idCode, false)) return;
    if (button.QJustPressed()) answering = !button.disabled && button.strUserEvent != kSecond && AnsweredByReadyWeapon();
    if (!answering) return;
    button.strUserEvent = kReload;
    if (!button.QPressed()) answering = false;
}

// The player's controls read the frame's events before the menus' do, so a handler of MenuControls is too late.
void (*originalPlayerInput)(RE::PlayerControls*, RE::InputEvent*){};
void PlayerInput(RE::PlayerControls* controls, RE::InputEvent* head)
{
    for (auto* event = head; event; event = event->next)
        if (event->eventType == RE::INPUT_EVENT_TYPE::kButton) HandOnPromptKey(*static_cast<RE::ButtonEvent*>(event));
    originalPlayerInput(controls, head);
}

void HookPlayerInput()
{
    auto* controls = RE::PlayerControls::GetSingleton();
    if (!controls) {
        spdlog::error("activate choices: no player controls; Play and Eat stay on Reload's key");
        return;
    }
    // The original is stored first: input can run as soon as the slot is written.
    auto** slot = *reinterpret_cast<void***>(controls);
    originalPlayerInput = reinterpret_cast<decltype(originalPlayerInput)>(*slot);
    REL::WriteSafeData(reinterpret_cast<std::uintptr_t>(slot), &PlayerInput);
}

bool Redirect(REL::Trampoline& trampoline, REL::VariantID function, REL::Offset call, ButtonsFn hook)
{
    const auto site = REL::Relocation<std::uintptr_t>{ function }.address() + call.offset();
    const auto target = REL::Relocation<std::uintptr_t>{ ids::ActivateChoices::GetAllButtonsForUserEvent }.address();
    if (!fusionfixes::scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) return false;
    originalButtons = reinterpret_cast<ButtonsFn>(target);
    trampoline.write_call<5>(site, hook);
    return true;
}

void InstallChoiceKeys()
{
    static REL::Trampoline trampoline{ "FusionFramework_ActivateChoices" };
    trampoline.create(32);
    if (!Redirect(trampoline, ids::ActivateChoices::RefreshQuickLootHints, ids::ActivateChoices::ChoiceHintCall, &ChoiceHintButtons))
        spdlog::warn("activate choices: the quick-loot hint code differs; its third choice stays on Jump");
    if (!Redirect(trampoline, ids::ActivateChoices::RefreshRolloverHints, ids::ActivateChoices::SecondHintCall, &SecondHintButtons))
        spdlog::warn("activate choices: the rollover hint code differs; the second prompt shows Reload's key");
}

void InstallHooks()
{
    std::call_once(installed, [] {
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::ActivateChoiceListener[0] };
        // write_vfunc publishes the slot before it returns the original: the HUD can call it in between.
        const auto* slots = reinterpret_cast<const std::uintptr_t*>(table.address());
        originalUpdate = reinterpret_cast<decltype(originalUpdate)>(slots[1]);
        originalRelease = reinterpret_cast<decltype(originalRelease)>(slots[3]);
        table.write_vfunc(1, UpdatePickRef);
        table.write_vfunc(3, OnButtonRelease);
        hooked = originalUpdate && originalRelease;
        InstallChoiceKeys();
        spdlog::info("activate choices: listener hooked");
    });
}
}

bool AddProvider(std::int32_t order, Provider provider)
{
    if (!provider.offer || !provider.chosen) return false;
    providers.Add(order, provider);
    InstallHooks();
    return hooked;
}

int SecondPromptKey(bool gamepad)
{
    using Device = RE::INPUT_DEVICE;
    const auto keys = ChosenKeys();
    const auto* controls = RE::ControlMap::GetSingleton();
    const auto button = [&](Device device) {
        const auto own = keys.device[std::to_underlying(device)];
        return own != kFollowsReload ? own : controls ? static_cast<int>(controls->GetMappedKey(kReload, device)) : int{ kNoKey };
    };
    if (gamepad) return fusionui::keys::FromGamepadMask(static_cast<unsigned>(button(Device::kGamepad)));
    if (const int key = button(Device::kKeyboard); key != kNoKey) return key;
    const int mouse = button(Device::kMouse);
    return mouse >= 0 && mouse < 8 ? 256 + mouse : 0;
}

void AddReadyWeaponPrompt(bool (*answers)(RE::TESObjectREFR&))
{
    if (answers) readyWeaponPrompts.Add(0, answers);
}

bool IsSecondPrompt(const RE::ButtonEvent& event)
{
    return IsPromptKey(ChosenKeys(), static_cast<std::size_t>(std::to_underlying(event.device.get())), event.idCode, true);
}

void InstallSecondPrompt()
{
    const auto describe = [](fusionui::keys::Binding& binding) {
        binding.conditions = translations::Text("The choice under E on what you look at: a companion's Team, a settler's Recruit, Trade, Eat, Play. "
                                                "Unbound: the Reload key. Shift, Ctrl, Alt and held buttons are ignored.");
        // The page reads the hotkeys again after every change of one.
        F4SE::GetTaskInterface()->AddTask([] {
            LinkSecondPrompt();
            RefreshRolloverHints();
        });
    };
    fusionui::keys::RegisterHandledHotkey(kHotkeyProvider, "Fusion Framework", { kSecondPromptKey, "Second activate prompt" }, describe);
    fusionui::keys::RegisterHandledHotkey(kHotkeyProvider, "Fusion Framework", { kSecondPromptPad, "Second activate prompt (controller)" }, describe);
    InstallHooks();
    LinkSecondPrompt();
    HookPlayerInput();
}
}
