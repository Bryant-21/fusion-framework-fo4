#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/InputHandlers.h"
#include "fusionframework/LeftHand.h"
#include "fusionui/Keybindings.h"
#include "fusionui/fo4/MenuRefs.h"

#include <array>
#include <atomic>
#include <string>
#include <string_view>
#include <utility>

// The Set Offhand hint on the game's own Pip-Boy bar, for players without Fusion HUD. It goes through the classes every
// PipboyMenu.swf shares (vanilla, FallUI and DEF_UI keep them), so no interface file is replaced.
namespace fusionframework::lefthand {
std::string KeyCap();
PadButton ChosenPadButton();
struct OffhandRow {
    const RE::TESForm* item{};
    std::uint32_t stackID{};
};
std::string OffhandLabel(const OffhandRow& row);
void PressPipboyOffhand();
OffhandRow StockSelection();

namespace {
using Value = Scaleform::GFx::Value;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);

constexpr const char* kHint = "FusionOffhandHint";
Advance originalAdvance{};
// Written when the movie advances, read by the input handlers.
std::atomic<OffhandRow> selected{};
// The button the hint shows now.
std::atomic<PadButton> offered{};

constexpr auto kView = static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kBack), kLB = static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kLShoulder),
               kRB = static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kRShoulder), kA = static_cast<std::uint32_t>(RE::BS_BUTTON_CODE::kAButton);

// BSButtonHint looks a button's name up for its letter in the controller font and shows any other text as it is, so a
// chord is written as its two letters (known for View + LB, RB and A; any other chord shows its second button).
std::pair<std::string, std::string> Glyphs(PadButton pad)
{
    if (pad.view && (pad.button == kLB || pad.button == kRB || pad.button == kA))
        return pad.button == kLB ? std::pair{ "zg", "EG" } : pad.button == kRB ? std::pair{ "zm", "EL" } : std::pair{ "za", "EA" };
    auto xenon = fusionui::keys::PadHintName(fusionui::keys::FromGamepadMask(pad.button));
    return { xenon.starts_with("Xenon_") ? "PSN_" + xenon.substr(6) : xenon, xenon };
}

bool Flag(const Value& object, const char* name)
{
    Value value;
    return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
}

std::uint32_t Unsigned(const Value& value)
{
    return value.IsUInt() ? value.GetUInt() : value.IsInt() ? static_cast<std::uint32_t>(value.GetInt())
        : value.IsNumber() ? static_cast<std::uint32_t>(value.GetNumber()) : 0;
}

OffhandRow SelectedRow(const RE::PipboyMenu& menu, const Value& page)
{
    if (menu.disableInputCounter || menu.showingModalMessage || menu.pipboyHiddenByAnotherMenu) return {};
    Value list, entry, id, stacks, stack, modal;
    // The favorites cross and the drop quantity lie over the list; the component view hides it.
    if (page.GetMember("ModalFadeRect_mc", &modal) && Flag(modal, "visible")) return {};
    if (!page.GetMember("List_mc", &list) || !Flag(list, "visible")) return {};
    if (!list.GetMember("selectedEntry", &entry) || !entry.IsObject() || !entry.GetMember("formID", &id)) return {};
    const auto formID = Unsigned(id);
    const auto* item = formID ? RE::TESForm::GetFormByID(formID) : nullptr;
    if (!Takes(item)) return {};
    // The row lists the stacks it stands for, all alike.
    const bool known = entry.GetMember("StackID", &stacks) && stacks.IsArray() && stacks.GetArraySize() && stacks.GetElement(0, &stack);
    return { item, known ? Unsigned(stack) : 0xFFFFFFFF };
}

class Click final : public Scaleform::GFx::FunctionHandler {
    void Call(const Params&) override { PressPipboyOffhand(); }
};

bool OnLB(const Value& hint)
{
    Value button;
    return hint.IsObject() && hint.GetMember("XenonButton", &button) && button.IsString() && std::string_view(button.GetString()) == "Xenon_L1";
}

// A page's hints are an AS3 Vector, which only its own methods walk.
class CountLB final : public Scaleform::GFx::FunctionHandler {
public:
    int shown{};

private:
    void Call(const Params& params) override
    {
        if (params.argCount && Flag(params.args[0], "ButtonVisible") && OnLB(params.args[0])) ++shown;
    }
};

// Whether a shown hint other than ours (`own` of them) is on LB: Cycle Damage, Component View, FallUI's modifier.
bool TakesLB(Scaleform::GFx::Movie& movie, Value& hints, int own)
{
    static CountLB count;
    Value callback;
    movie.CreateFunction(&callback, &count);
    count.shown = 0;
    return !hints.Invoke("forEach", nullptr, &callback, 1) || count.shown > own;
}

// The hint is kept on the bar, a dynamic class, so it lives exactly as long as its movie.
bool HintOf(Scaleform::GFx::Movie& movie, Value& bar, Value& hint)
{
    if (bar.GetMember(kHint, &hint) && hint.IsObject()) return true;
    static Click click;
    Value callback;
    movie.CreateFunction(&callback, &click);
    const auto key = Key() ? KeyCap() : std::string{};
    const std::array<Value, 6> args{ Value(""), Value(key.c_str()), Value("PSN_Select"), Value("Xenon_Select"), Value(1u), callback };
    movie.CreateObject(&hint, "Shared.AS3.BSButtonHintData", args.data(), static_cast<std::uint32_t>(args.size()));
    return hint.IsObject() && bar.SetMember(kHint, hint);
}

void ShowHint(RE::PipboyMenu& menu, Value& page, const OffhandRow& row)
{
    Value bar, hint;
    if (!menu.uiMovie || !menu.menuObj.GetMember("ButtonHintBar_mc", &bar) || !bar.IsObject()) return;
    if (!row.item) {
        if (bar.GetMember(kHint, &hint) && hint.IsObject()) hint.SetMember("ButtonVisible", Value(false));
        return;
    }
    if (!HintOf(*menu.uiMovie, bar, hint)) {
        static std::atomic_flag said;
        if (!said.test_and_set()) spdlog::warn("left hand: this Pip-Boy has no stock hint bar; Set Offhand has no hint, the key still works");
        return;
    }
    // Every page brings its own list of hints.
    Value hints, at;
    if (!page.GetMember("buttonHintDataV", &hints) || !hints.Invoke("indexOf", &at, &hint, 1)) return;
    const bool absent = (at.IsInt() && at.GetInt() < 0) || (at.IsNumber() && at.GetNumber() < 0);
    auto pad = ChosenPadButton();
    // View also tilts the Pip-Boy while it is held, so it only stands in where LB is taken.
    if (pad.button == kLB && !pad.view && TakesLB(*menu.uiMovie, hints, !absent && Flag(hint, "ButtonVisible") && OnLB(hint) ? 1 : 0)) pad = { kView };
    offered = pad;
    const auto key = Key() ? KeyCap() : std::string{};
    const auto [psn, xenon] = Glyphs(pad);
    const std::array<Value, 3> buttons{ Value(key.c_str()), Value(psn.c_str()), Value(xenon.c_str()) };
    hint.Invoke("SetButtons", nullptr, buttons.data(), static_cast<std::uint32_t>(buttons.size()));
    if (absent) {
        hints.Invoke("push", nullptr, &hint, 1);
        bar.Invoke("SetButtonHintData", nullptr, &hints, 1);
    }
    hint.SetMember("ButtonText", Value(OffhandLabel(row).c_str()));
    hint.SetMember("ButtonVisible", Value(true));
}

void AdvancePipboy(RE::IMenu* self, float delta, std::uint64_t time)
{
    originalAdvance(self, delta, time);
    auto& menu = *static_cast<RE::PipboyMenu*>(self);
    Value page;
    if (!menu.menuObj.IsObject() || !menu.menuObj.GetMember("CurrentPage", &page) || !page.IsObject()) {
        selected = OffhandRow{};
        return;
    }
    const auto row = SelectedRow(menu, page);
    selected = row;
    ShowHint(menu, page, row);
}

// Ahead of the Pip-Boy, which would equip on the A of View + A.
class PadUser final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        return event && event->eventType == RE::INPUT_EVENT_TYPE::kButton && event->device == RE::INPUT_DEVICE::kGamepad;
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        const auto code = static_cast<std::uint32_t>(event->GetBSButtonCode());
        const auto pad = offered.load();
        if (held_ && code == held_) {
            if (!event->QPressed()) held_ = 0;
        } else {
            const bool view = view_;
            if (code == kView) view_ = event->QPressed();
            if (!event->QJustPressed() || code != pad.button || (pad.view && !view) || !StockSelection().item) return;
            PressPipboyOffhand();
            // View keeps tilting the Pip-Boy while held; any other button would also act on the page.
            if (code == kView) return;
            held_ = code;
        }
        auto* taken = const_cast<RE::ButtonEvent*>(event);
        taken->disabled = true;
        taken->handled = RE::InputEvent::HANDLED_RESULT::kStop;
    }

private:
    std::uint32_t held_{};  // the button pressed: its repeats and release go with its press
    bool view_{};
};
}  // namespace

OffhandRow StockSelection()
{
    static const RE::BSFixedString pipboy("PipboyMenu"), examine("ExamineMenu"), message("MessageBoxMenu");
    namespace menurefs = fusionui::fo4::menurefs;
    if (!menurefs::IsOpen(pipboy) || menurefs::IsOpen(examine) || menurefs::IsOpen(message)) return {};
    // A search field (FallUI) is being typed into.
    const auto* controls = RE::ControlMap::GetSingleton();
    return controls && controls->byTextEntryCount > 0 ? OffhandRow{} : selected.load();
}

void InstallStockPipboy()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::PipboyMenu[0] };
    // The menu may already advance on another thread, so the original is stored before the slot is written.
    originalAdvance = reinterpret_cast<Advance>(reinterpret_cast<const std::uintptr_t*>(table.address())[4]);
    table.write_vfunc(4, &AdvancePipboy);
    static PadUser pad;
    input::RegisterFront(&pad);
    spdlog::info("left hand: no Fusion HUD; Set Offhand is on the game's own Pip-Boy");
}
}  // namespace fusionframework::lefthand
