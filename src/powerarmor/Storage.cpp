#include "fusionframework/Game.h"
#include "fusionframework/PapyrusCompat.h"
#include "../fusionpapyrus/Providers.h"
#include "CustomName.h"
#include "Placement.h"
#include "Storage.h"
#include "RecordText.h"
#include "Settings.h"
#include "Text.h"

#include "../LegacyMods.h"
#include "HudProvider.h"
#include "fusionframework/Api.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Translations.h"
#include "fusionframework/contracts/B21Stash.h"

#include <array>
#include <cctype>
#include <cstring>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

// The COLLECT rollover choice is a perk entry point (Add Activate Choice) in the plugin, the same
// mechanism as the TRADE choice on vendors. This module only pushes the MOD SETTINGS toggle into
// the storage quest script, which adds or removes that perk, and bridges the placement
// session's results back to the same script.

namespace fusionframework::powerarmor::storage {
namespace {

constexpr const char*      kPlugin{ "FusionFramework.esl" };
constexpr std::uint32_t    kQuestID{ 0x000804 };
constexpr std::uint32_t    kDockListID{ 0x00080C };
constexpr const char*      kQuestScript{ "FusionFramework:PowerArmorStorage" };
constexpr std::string_view kNativeScript{ "FusionFramework:PowerArmorNative" };
constexpr const char*      kPauseMenu{ "PauseMenu" };
constexpr std::uint32_t    kPowerArmorKeywordID{ 0x04D8A1 };  // ArmorTypePower
constexpr std::uint32_t    kPlainFrameID{ 0x225A5F };  // PowerArmorFrameNoStealCore
constexpr std::uint32_t    kWorkshopKeywordID{ 0x054BA7 };  // WorkshopKeyword
constexpr const char*      kFallout4{ "Fallout4.esm" };
// DLC05WorkshopPowerArmorDisplay*: frames on these stands are docked like at a power armor station.
constexpr const char*      kContraptions{ "DLCworkshop02.esm" };
constexpr std::array<std::uint32_t, 4> kContraptionsDocks{ 0x000930, 0x000934, 0x000935, 0x000936 };

using Packer = std::function<bool(RE::BSScript::IVirtualMachine&, RE::BSScrapArray<RE::BSScript::Variable>&)>;

bool                g_installed{ false };
bool                g_loggedNoVM{ false };
bool                g_loggedNoQuest{ false };
bool                g_loggedRejected{ false };
const B21Stash_Api* g_stash{ nullptr };
RE::BGSKeyword*     g_workshopKeyword{ nullptr };

void LogOnce(bool& a_flag, const char* a_message)
{
    if (!a_flag) {
        a_flag = true;
        spdlog::error("{}", a_message);
    }
}

std::optional<settings::Values> g_dispatched;

bool PackRef(RE::BSScript::IVirtualMachine& a_vm, RE::TESObjectREFR* a_ref, RE::BSScript::Variable& a_out)
{
    if (!a_ref) {
        return true;  // stays None
    }
    if (!fusionframework::papyrus::PackForm(a_vm, RE::BSScript::GetVMTypeID<RE::TESObjectREFR>(), a_ref, a_out)) {
        spdlog::error("pastorage: failed to bind reference {:08X}", a_ref->GetFormID());
        return false;
    }
    return true;
}

bool DispatchToQuest(const char* a_function, Packer a_pack)
{
    auto*      game = RE::GameVM::GetSingleton();
    const auto vm = game ? game->GetVM() : nullptr;
    if (!vm) {
        LogOnce(g_loggedNoVM, "pastorage: no Papyrus VM; call not dispatched");
        return false;
    }

    auto* handler = RE::TESDataHandler::GetSingleton();
    auto* quest = handler ? fusionframework::forms::LookupForm<RE::TESQuest>(kQuestID, kPlugin) : nullptr;
    if (!quest) {
        LogOnce(g_loggedNoQuest, "pastorage: quest 000804 not found in FusionFramework.esl; call not dispatched");
        return false;
    }

    auto&      handles = vm->GetObjectHandlePolicy();
    const auto handle = handles.GetHandleForObject(RE::BSScript::GetVMTypeID<RE::TESQuest>(), quest);
    if (handle == handles.EmptyHandle()) {
        LogOnce(g_loggedRejected, "pastorage: storage quest has no VM handle; call not dispatched");
        return false;
    }

    const RE::BSTThreadScrapFunction<bool(RE::BSScrapArray<RE::BSScript::Variable>&)> arguments{
        [vm, pack = std::move(a_pack)](RE::BSScrapArray<RE::BSScript::Variable>& out) {
            return pack(*vm, out);
        } };
    if (!vm->DispatchMethodCall(handle, kQuestScript, a_function, arguments,
                                RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor>{})) {
        LogOnce(g_loggedRejected, "pastorage: call rejected by the VM; is FusionFramework:PowerArmorStorage attached to quest 000804?");
        return false;
    }
    return true;
}

void SyncEnabled(bool a_force)
{
    const settings::Values settings = settings::Load();
    if (!a_force && g_dispatched && *g_dispatched == settings) {
        return;
    }
    const bool sent = DispatchToQuest("SetSettings",
        [settings](RE::BSScript::IVirtualMachine&, RE::BSScrapArray<RE::BSScript::Variable>& out) {
            RE::BSScrapArray<RE::BSScript::Variable> values{ 3 };
            values[0] = settings.enabled;
            values[1] = settings.recall;
            values[2] = static_cast<std::int32_t>(settings.maxTracked);
            out = std::move(values);
            return true;
        });
    if (sent) {
        g_dispatched = settings;
        spdlog::info("pastorage: collect {}, recall {} (tracking up to {} frames)", settings.enabled ? "on" : "off",
                     settings.recall ? "on" : "off", settings.maxTracked);
    }
}

// MOD SETTINGS opens from the pause menu, so its changes are picked up when that closes.
class PauseWatch : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
{
public:
    static PauseWatch* GetSingleton()
    {
        static PauseWatch singleton;
        return std::addressof(singleton);
    }

    RE::BSEventNotifyControl ProcessEvent(
        const RE::MenuOpenCloseEvent& a_event,
        RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (!a_event.opening && a_event.menuName == kPauseMenu) {
            SyncEnabled(false);
        }
        return RE::BSEventNotifyControl::kContinue;
    }
};

void OnConfirmed(const placement::Confirmed& a_result)
{
    DispatchToQuest("OnPlacementConfirmed",
        [a_result](RE::BSScript::IVirtualMachine& vm, RE::BSScrapArray<RE::BSScript::Variable>& out) {
            RE::BSScrapArray<RE::BSScript::Variable> values{ 6 };
            if (!PackRef(vm, a_result.frame, values[0]) || !PackRef(vm, a_result.token, values[1])) {
                return false;
            }
            values[2] = a_result.x;
            values[3] = a_result.y;
            values[4] = a_result.z;
            values[5] = a_result.angleZ;
            out = std::move(values);
            return true;
        });
}

void OnCancelled(RE::TESObjectREFR* a_frame, RE::TESObjectREFR* a_token)
{
    DispatchToQuest("OnPlacementCancelled",
        [a_frame, a_token](RE::BSScript::IVirtualMachine& vm, RE::BSScrapArray<RE::BSScript::Variable>& out) {
            RE::BSScrapArray<RE::BSScript::Variable> values{ 2 };
            if (!PackRef(vm, a_frame, values[0]) || !PackRef(vm, a_token, values[1])) {
                return false;
            }
            out = std::move(values);
            return true;
        });
}

// "T-51 Chest Piece" -> "T-51", "Raider Power Chest Piece" -> "Raider": every English vanilla and Creation Club
// piece name starts with its model. Other languages put it anywhere ("Plastron T-51") or write on without a space (Chinese),
// so there only a model number is taken: the word around the first digit, up to the first other character.
std::string ModelOf(std::string_view a_piece, bool a_english)
{
    if (a_english) {
        return std::string{ a_piece.substr(0, a_piece.find(' ')) };
    }
    const auto digit = a_piece.find_first_of("0123456789");
    if (digit == std::string_view::npos) {
        return {};
    }
    const auto space = a_piece.rfind(' ', digit);
    const auto begin = space == std::string_view::npos ? 0 : space + 1;
    auto       end = digit;
    while (end < a_piece.size() && (std::isalnum(static_cast<unsigned char>(a_piece[end])) || a_piece[end] == '-')) {
        ++end;
    }
    return std::string{ a_piece.substr(begin, end - begin) };
}

// "T-51 Chassis" after the frame's pieces, torso preferred, else "Power Armor Chassis".
RE::BSFixedString ChassisName(std::monostate, RE::TESObjectREFR* a_frame)
{
    const auto unknown = i18n::Text("Power Armor Chassis");
    if (!a_frame || !a_frame->inventoryList) {
        return RE::BSFixedString{ unknown.c_str() };
    }
    constexpr std::uint32_t kTorsoSlot{ 1u << (41 - 30) };
    const bool              english = fusionframework::translations::GameLanguage() == "en";
    static RE::BGSKeyword* powerKeyword = [] {
        auto* handler = RE::TESDataHandler::GetSingleton();
        return handler ? fusionframework::forms::LookupForm<RE::BGSKeyword>(kPowerArmorKeywordID, kFallout4) : nullptr;
    }();
    std::string best;
    bool        bestIsTorso{ false };
    {
        RE::BSAutoReadLock lock{ a_frame->inventoryList->rwLock };
        for (const auto& item : a_frame->inventoryList->data) {
            auto* armor = item.object ? item.object->As<RE::TESObjectARMO>() : nullptr;
            if (!armor || (powerKeyword && !armor->HasKeyword(powerKeyword))) {
                continue;
            }
            const char* name = armor->GetFullName();
            if (!name || !*name) {
                continue;
            }
            auto       model = ModelOf(name, english);
            const bool torso = (armor->bipedModelData.bipedObjectSlots & kTorsoSlot) != 0;
            if (!model.empty() && (best.empty() || (torso && !bestIsTorso))) {
                best = std::move(model);
                bestIsTorso = torso;
            }
        }
    }
    return RE::BSFixedString{ best.empty() ? unknown.c_str() : i18n::Format("{} Chassis", best).c_str() };
}

// The script's corner messages, in the player's language. False for an unknown notice: the script then shows its own.
bool Notify(std::monostate, std::int32_t a_notice, float a_seconds)
{
    std::string text;
    switch (a_notice) {
    case 1: text = i18n::Text("Power Armor Chassis added to your inventory."); break;
    case 2: text = i18n::Format("Power Armor returns to your inventory in {} seconds.", static_cast<int>(a_seconds)); break;
    case 3: text = i18n::Text("Power Armor returned to your inventory."); break;
    case 4: text = i18n::Text("A lost Power Armor Chassis was returned to your inventory."); break;
    case 5: text = i18n::Text("A Power Armor Chassis can only be stored in a settlement workbench or a stash box."); break;
    default: return false;
    }
    RE::SendHUDMessage::ShowHUDMessage(text.c_str(), nullptr, false, true);
    return true;
}

// What the game's own frames are called in its language; empty when a mod renamed them.
std::string_view PlainFrameName()
{
    static const std::string plain = [] {
        const auto* frame = fusionframework::forms::LookupForm<RE::TESFurniture>(kPlainFrameID, kFallout4);
        const auto* file = frame ? frame->GetFile(-1) : nullptr;
        const char* name = file && file->GetFilename() == kFallout4 ? frame->GetFullName() : nullptr;
        return std::string{ name ? name : "" };
    }();
    return plain;
}

// The name a frame or chassis goes by: a rename, else the one a quest or another mod gave the frame. Empty for the
// game's plain "Power Armor", which says nothing about the frame.
std::string OwnName(RE::TESObjectREFR* a_ref)
{
    const std::string custom = CustomNameOf(a_ref ? a_ref->extraList.get() : nullptr);
    const auto*       base = a_ref ? a_ref->GetObjectReference() : nullptr;
    if (!custom.empty() || !base || !base->Is(RE::ENUM_FORM_ID::kFURN)) {
        return custom;
    }
    const char*            shown = a_ref->GetDisplayFullName();
    const std::string_view name{ shown ? shown : "" };
    return name == PlainFrameName() || name == "Power Armor" || name == i18n::Text("Power Armor") ? std::string{} : std::string{ name };
}

RE::BSFixedString CustomName(std::monostate, RE::TESObjectREFR* a_ref)
{
    return RE::BSFixedString{ OwnName(a_ref).c_str() };
}

// Player names are copied here rather than through Papyrus, whose pooled strings compare without
// case: a "Test" passed through a script variable could come back as an existing "test".
bool KeepCustomName(std::monostate, RE::TESObjectREFR* a_from, RE::TESObjectREFR* a_to, RE::BSFixedString a_unless)
{
    const std::string name = CustomNameOf(a_from ? a_from->extraList.get() : nullptr);
    const char* unless = a_unless.c_str() ? a_unless.c_str() : "";
    if (name.empty() || !a_to || !a_to->extraList || _stricmp(name.c_str(), unless) == 0) {
        return false;
    }
    SetCustomName(*a_to->extraList, name.c_str());
    return true;
}

// The frame's own name when it has one, else asFallback; aiSuffix > 1 appends " (n)".
RE::BSFixedString NameChassis(std::monostate, RE::TESObjectREFR* a_token, RE::TESObjectREFR* a_frame,
                              RE::BSFixedString a_fallback, std::int32_t a_suffix)
{
    if (!a_token || !a_token->extraList) {
        return RE::BSFixedString{ "" };
    }
    std::string name = OwnName(a_frame);
    if (name.empty()) {
        name = a_fallback.c_str() ? a_fallback.c_str() : "";
    }
    if (a_suffix > 1) {
        name += std::format(" ({})", a_suffix);
    }
    SetCustomName(*a_token->extraList, name.c_str());
    return RE::BSFixedString{ name.c_str() };
}

bool BeginPlacement(std::monostate, RE::TESObjectREFR* a_frame, RE::TESObjectREFR* a_token)
{
    const bool started = placement::Begin(a_frame, a_token);
    if (!started) {
        spdlog::warn("pastorage: placement refused for frame {:08X}; frame stays where it was dropped",
                     a_frame ? a_frame->GetFormID() : 0u);
    }
    return started;
}

bool PlacementBusy(std::monostate)
{
    return placement::IsOpen();
}

RE::TESObjectREFR* StashHome(std::monostate)
{
    return g_stash ? g_stash->stashHome() : nullptr;
}

// The contract is published while the shared stash is off too: then its home is null and a chassis may be kept in
// any settlement workbench.
bool IsStashMember(std::monostate, RE::TESObjectREFR* a_ref)
{
    if (g_stash && g_stash->stashHome()) {
        return g_stash->isStashMember(a_ref);
    }
    return a_ref && g_workshopKeyword && a_ref->HasKeyword(g_workshopKeyword);
}

void FindStash()
{
    g_stash = fusionframework::api::Find<B21Stash_Api>(kB21StashApi);
    if (!FUSIONFRAMEWORK_API_HAS(g_stash, isStashMember)) {
        g_stash = nullptr;
    }
    g_workshopKeyword = fusionframework::forms::LookupForm<RE::BGSKeyword>(kWorkshopKeywordID, kFallout4);
    spdlog::info("pastorage: chassis storage containers: {}", g_stash ? "the shared stash while it is on, else settlement workbenches" : "settlement workbenches");
}

// Not saved: the list form is rebuilt from the plugin on every launch.
void AddContraptionsDocks()
{
    auto* docks = fusionframework::forms::LookupForm<RE::BGSListForm>(kDockListID, kPlugin);
    if (!docks || !fusionframework::forms::LoadedFile(kContraptions)) {
        return;
    }
    for (const auto id : kContraptionsDocks) {
        if (auto* form = fusionframework::forms::LookupForm(id, kContraptions); form && !docks->ContainsItem(form)) {
            docks->arrayOfForms.push_back(form);
        }
    }
}

bool RegisterFunctions(RE::BSScript::IVirtualMachine* a_vm)
{
    if (!a_vm) {
        return false;
    }
    a_vm->BindNativeMethod(kNativeScript, "BeginPlacement", BeginPlacement);
    a_vm->BindNativeMethod(kNativeScript, "PlacementBusy", PlacementBusy);
    a_vm->BindNativeMethod(kNativeScript, "ChassisName", ChassisName);
    a_vm->BindNativeMethod(kNativeScript, "Notify", Notify);
    a_vm->BindNativeMethod(kNativeScript, "CustomName", CustomName);
    a_vm->BindNativeMethod(kNativeScript, "KeepCustomName", KeepCustomName);
    a_vm->BindNativeMethod(kNativeScript, "NameChassis", NameChassis);
    a_vm->BindNativeMethod(kNativeScript, "StashHome", StashHome);
    a_vm->BindNativeMethod(kNativeScript, "IsStashMember", IsStashMember);
    return true;
}

} // namespace

bool RegisterPapyrus()
{
    auto* papyrus = F4SE::GetPapyrusInterface();
    return papyrus && papyrus->Register(RegisterFunctions);
}

void Install()
{
    if (legacy::DllLoaded(legacy::Mod::kPowerArmor)) {
        spdlog::warn("pastorage: B21_PowerArmor.dll is loaded and runs power armor storage; Fusion Framework's stays off");
        return;
    }
    const bool plugin = fusionframework::forms::LoadedFile(kPlugin) != nullptr;
    settings::RegisterPage(!plugin);
    if (!plugin) {
        spdlog::warn("pastorage: {} is not in the load order; power armor storage off", kPlugin);
        return;
    }
    recordtext::Apply();
    FindStash();
    AddContraptionsDocks();
    hudprovider::Register();
    auto* ui = RE::UI::GetSingleton();
    if (!ui) {
        spdlog::error("pastorage: UI unavailable; settings changes are NOT watched");
        return;
    }
    ui->RegisterSink<RE::MenuOpenCloseEvent>(PauseWatch::GetSingleton());
    if (!placement::Install(OnConfirmed, OnCancelled)) {
        spdlog::error("pastorage: placement unavailable; power armor storage off");
        return;
    }
    g_installed = true;
    spdlog::info("pastorage: installed");
}

void OnGameLoaded()
{
    if (!g_installed) return;
    recordtext::Apply();
    g_dispatched.reset();
    g_loggedRejected = false;
    SyncEnabled(true);
}

} // namespace fusionframework::powerarmor::storage

namespace fusionframework::powerarmor::storage {
namespace {
void Collect(RE::Actor* actor, RE::TESObjectREFR* frame)
{
    if (!frame || actor != RE::PlayerCharacter::GetSingleton()) return;
    DispatchToQuest("CollectFrame", [frame](RE::BSScript::IVirtualMachine& vm, RE::BSScrapArray<RE::BSScript::Variable>& out) {
        RE::BSScrapArray<RE::BSScript::Variable> values{ 1 };
        if (!PackRef(vm, frame, values[0])) return false;
        out = std::move(values);
        return true;
    });
}

const FusionPapyrus_PowerArmor fusionPapyrusTable{ sizeof(FusionPapyrus_PowerArmor), Collect };
}

void ProvideFusionPapyrus()
{
    if (legacy::DllLoaded(legacy::Mod::kPowerArmor)) return;
    if (!fusionpapyrus::providers::Provide(fusionpapyrus::providers::kPowerArmor, &fusionPapyrusTable))
        spdlog::info("FusionPapyrus not loaded; Fusion:FO76 CollectPowerArmor stays neutral");
}
}  // namespace fusionframework::powerarmor::storage
