#include <F4SE/F4SE.h>
#include <RE/Fallout.h>
#include <spdlog/spdlog.h>
#include "fusionframework/InputHandlers.h"
#include "fusionframework/LeftHand.h"

#include <array>
#include <atomic>
#include <string>

// The Set Offhand hint on the game's own Pip-Boy bar, for players without Fusion HUD. It goes through the classes every
// PipboyMenu.swf shares (vanilla, FallUI and DEF_UI keep them), so no interface file is replaced.
namespace fusionframework::lefthand {
std::string KeyCap();
std::string OffhandLabel(const RE::TESForm* item);
void PressPipboyOffhand();
const RE::TESForm* StockSelection();

namespace {
using Value = Scaleform::GFx::Value;
using Advance = void (*)(RE::IMenu*, float, std::uint64_t);

constexpr const char* kHint = "FusionOffhandHint";
Advance originalAdvance{};
// Written when the movie advances, read by the input handlers.
std::atomic<const RE::TESForm*> selected{};

bool Flag(const Value& object, const char* name)
{
    Value value;
    return object.IsObject() && object.GetMember(name, &value) && value.IsBoolean() && value.GetBoolean();
}

const RE::TESForm* SelectedRow(const RE::PipboyMenu& menu, const Value& page)
{
    if (menu.disableInputCounter || menu.showingModalMessage || menu.pipboyHiddenByAnotherMenu) return nullptr;
    Value list, entry, id, modal;
    // The favorites cross and the drop quantity lie over the list; the component view hides it.
    if (page.GetMember("ModalFadeRect_mc", &modal) && Flag(modal, "visible")) return nullptr;
    if (!page.GetMember("List_mc", &list) || !Flag(list, "visible")) return nullptr;
    if (!list.GetMember("selectedEntry", &entry) || !entry.IsObject() || !entry.GetMember("formID", &id)) return nullptr;
    const auto formID = id.IsUInt() ? id.GetUInt() : id.IsInt() ? static_cast<std::uint32_t>(id.GetInt())
                        : id.IsNumber() ? static_cast<std::uint32_t>(id.GetNumber()) : 0;
    const auto* item = formID ? RE::TESForm::GetFormByID(formID) : nullptr;
    return Takes(item) ? item : nullptr;
}

class Click final : public Scaleform::GFx::FunctionHandler {
    void Call(const Params&) override { PressPipboyOffhand(); }
};

// The hint is kept on the bar, a dynamic class, so it lives exactly as long as its movie.
bool HintOf(Scaleform::GFx::Movie& movie, Value& bar, Value& hint)
{
    if (bar.GetMember(kHint, &hint) && hint.IsObject()) return true;
    static Click click;
    Value callback;
    movie.CreateFunction(&callback, &click);
    const auto key = Key() ? KeyCap() : std::string{};
    // View is the one pad button the inventory page leaves free.
    const std::array<Value, 6> args{ Value(""), Value(key.c_str()), Value("PSN_Select"), Value("Xenon_Select"), Value(1u), callback };
    movie.CreateObject(&hint, "Shared.AS3.BSButtonHintData", args.data(), static_cast<std::uint32_t>(args.size()));
    return hint.IsObject() && bar.SetMember(kHint, hint);
}

void ShowHint(RE::PipboyMenu& menu, Value& page, const RE::TESForm* item)
{
    Value bar, hint;
    if (!menu.uiMovie || !menu.menuObj.GetMember("ButtonHintBar_mc", &bar) || !bar.IsObject()) return;
    if (!item) {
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
    if ((at.IsInt() && at.GetInt() < 0) || (at.IsNumber() && at.GetNumber() < 0)) {
        hints.Invoke("push", nullptr, &hint, 1);
        bar.Invoke("SetButtonHintData", nullptr, &hints, 1);
    }
    hint.SetMember("ButtonText", Value(OffhandLabel(item).c_str()));
    hint.SetMember("ButtonVisible", Value(true));
}

void AdvancePipboy(RE::IMenu* self, float delta, std::uint64_t time)
{
    originalAdvance(self, delta, time);
    auto& menu = *static_cast<RE::PipboyMenu*>(self);
    Value page;
    if (!menu.menuObj.IsObject() || !menu.menuObj.GetMember("CurrentPage", &page) || !page.IsObject()) {
        selected = nullptr;
        return;
    }
    const auto* item = SelectedRow(menu, page);
    selected = item;
    ShowHint(menu, page, item);
}

class PadUser final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event && event->eventType == RE::INPUT_EVENT_TYPE::kButton ? event->As<RE::ButtonEvent>() : nullptr;
        return button && event->device == RE::INPUT_DEVICE::kGamepad && button->GetBSButtonCode() == RE::BS_BUTTON_CODE::kBack && StockSelection();
    }

    void OnButtonEvent(const RE::ButtonEvent* event) override
    {
        if (event->QJustPressed()) PressPipboyOffhand();
    }
};
}  // namespace

const RE::TESForm* StockSelection()
{
    static const RE::BSFixedString pipboy("PipboyMenu"), examine("ExamineMenu"), message("MessageBoxMenu");
    const auto* ui = RE::UI::GetSingleton();
    if (!ui || !ui->GetMenuOpen(pipboy) || ui->GetMenuOpen(examine) || ui->GetMenuOpen(message)) return nullptr;
    // A search field (FallUI) is being typed into.
    const auto* controls = RE::ControlMap::GetSingleton();
    return controls && controls->byTextEntryCount > 0 ? nullptr : selected.load();
}

void InstallStockPipboy()
{
    REL::Relocation<std::uintptr_t> table{ RE::VTABLE::PipboyMenu[0] };
    // The menu may already advance on another thread, so the original is stored before the slot is written.
    originalAdvance = reinterpret_cast<Advance>(reinterpret_cast<const std::uintptr_t*>(table.address())[4]);
    table.write_vfunc(4, &AdvancePipboy);
    static PadUser pad;
    input::Register(&pad);
    spdlog::info("left hand: no Fusion HUD; Set Offhand is on the game's own Pip-Boy");
}
}  // namespace fusionframework::lefthand
