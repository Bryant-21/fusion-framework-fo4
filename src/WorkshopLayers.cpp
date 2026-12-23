#include "fusionframework/Game.h"
#include "fusionframework/WorkshopJournal.h"
#include "fusionframework/WorkshopLayers.h"
#include "WorkshopLayerRules.h"
#include "WorkshopLayers.h"

#include <RE/E/ExtraLinkedRefChildren.h>
#include <RE/W/Workshop.h>

#include <set>

// Main thread only.
namespace fusionframework::workshop::layers {
namespace {
constexpr std::uint32_t kSaveTag = 'WLAY';
constexpr std::uint32_t kRecordVersion = 1;
constexpr std::uint32_t kMaxRecordBytes = 8u << 20;
constexpr RE::TESFormID kWorkshopItemKeyword = 0x054BA6;

Library settlements;
std::optional<std::pair<std::uint32_t, std::string>> unreadable;
RE::ObjectRefHandle bench;
// This session's hidden layers, and the references hiding them turned off (never one another mod turned off).
std::set<std::uint32_t> hidden;
std::vector<RE::ObjectRefHandle> disabled;

std::uint32_t Open()
{
    const auto ref = bench.get();
    return ref ? ref->GetFormID() : 0;
}

Settlement* Current()
{
    const auto workshop = Open();
    return workshop ? &settlements[workshop] : nullptr;
}

RE::BGSKeyword* WorkshopItemKeyword() { return RE::TESForm::GetFormByID<RE::BGSKeyword>(kWorkshopItemKeyword); }

// Every loaded built object of the open settlement in `layer`; settlers, the workbench and wires stay out of it.
std::vector<RE::NiPointer<RE::TESObjectREFR>> Loaded(const Settlement& settlement, std::uint32_t layer)
{
    std::vector<RE::NiPointer<RE::TESObjectREFR>> refs;
    const auto workbench = bench.get();
    auto* keyword = WorkshopItemKeyword();
    auto* children = workbench && workbench->extraList ? workbench->extraList->GetByType<RE::ExtraLinkedRefChildren>() : nullptr;
    if (!keyword || !children) return refs;
    for (const auto& child : children->linkedChildren) {
        if (child.keyword != keyword) continue;
        auto ref = child.REFR.get();
        const auto* base = ref ? ref->GetObjectReference() : nullptr;
        if (!ref || !base || ref->IsDeleted() || ref->GetFormType() == RE::ENUM_FORM_ID::kACHR || base->GetFormType() == RE::ENUM_FORM_ID::kBNDS)
            continue;
        if (settlement.LayerOf(ref->GetFormID()) == layer) refs.push_back(std::move(ref));
    }
    return refs;
}

void Hide(std::uint32_t layer)
{
    const auto* settlement = Current();
    if (!settlement) return;
    for (auto& ref : Loaded(*settlement, layer)) {
        if (ref->IsDisabled()) continue;
        ref->Disable();
        disabled.push_back(ref->GetHandle());
    }
}

void ShowAll()
{
    for (const auto& handle : disabled)
        if (const auto ref = handle.get(); ref && !ref->IsDeleted()) ref->Enable(false);
    disabled.clear();
}

void Changed(std::uint32_t workshop, const journal::Change& change)
{
    auto& settlement = settlements[workshop];
    if (change.kind == journal::Kind::Removed) settlement.Forget(change.ref);
    else if (!change.wire) settlement.Assign(change.ref, settlement.active);
}

class ModeWatch final : public RE::BSTEventSink<RE::Workshop::WorkshopModeEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::WorkshopModeEvent& event, RE::BSTEventSource<RE::Workshop::WorkshopModeEvent>*) override
    {
        ShowAll();
        hidden.clear();
        bench = event.start && event.workshop ? event.workshop->GetHandle() : RE::ObjectRefHandle{};
        return RE::BSEventNotifyControl::kContinue;
    }
};
ModeWatch watch;

void Install()
{
    static bool installed{};
    if (std::exchange(installed, true)) return;
    RE::Workshop::RegisterForWorkshopModeEvent(&watch);
    journal::Listen(Changed);
}

void Copy(char (&out)[kMaxName + 1], const std::string& name)
{
    const auto size = std::min<std::size_t>(name.size(), kMaxName);
    std::memcpy(out, name.data(), size);
    out[size] = 0;
}
}

std::uint32_t List(Info* out, std::uint32_t capacity)
{
    Install();
    const auto* settlement = Current();
    if (!settlement) return 0;
    std::uint32_t count{};
    const auto add = [&](std::uint32_t id, const std::string& name) {
        if (out && count < capacity) {
            auto& info = out[count];
            info = {};
            info.id = id;
            Copy(info.name, name);
            info.members = static_cast<std::uint32_t>(Loaded(*settlement, id).size());
            info.hidden = hidden.contains(id);
            info.active = settlement->active == id;
        }
        ++count;
    };
    add(kDefault, {});
    for (const auto& layer : settlement->layers) add(layer.id, layer.name);
    return count;
}

std::uint32_t Create(const char* name)
{
    Install();
    auto* settlement = Current();
    const auto id = settlement ? settlement->Create(name ? name : "") : std::nullopt;
    return id.value_or(0);
}

bool Rename(std::uint32_t layer, const char* name)
{
    auto* settlement = Current();
    return settlement && settlement->Rename(layer, name ? name : "");
}

bool Activate(std::uint32_t layer)
{
    Install();
    auto* settlement = Current();
    return settlement && settlement->Activate(layer);
}

std::uint32_t Active()
{
    const auto* settlement = Current();
    return settlement ? settlement->active : kDefault;
}

bool SetHidden(std::uint32_t layer, bool hide)
{
    auto* settlement = Current();
    if (!settlement || !settlement->Has(layer) || hidden.contains(layer) == hide) return false;
    if (hide) {
        hidden.insert(layer);
        Hide(layer);
    } else {
        hidden.erase(layer);
        // Show everything, then hide again what stays hidden: a reference may have moved layer while hidden.
        ShowAll();
        for (const auto still : hidden) Hide(still);
    }
    return true;
}

std::uint32_t Members(std::uint32_t layer, std::uint32_t* refs, std::uint32_t capacity)
{
    const auto* settlement = Current();
    if (!settlement) return 0;
    const auto loaded = Loaded(*settlement, layer);
    for (std::uint32_t i = 0; refs && i < capacity && i < loaded.size(); ++i) refs[i] = loaded[i]->GetFormID();
    return static_cast<std::uint32_t>(loaded.size());
}

void BeforeSave() { ShowAll(); }

void AfterSave()
{
    for (const auto layer : hidden) Hide(layer);
}

void Save(const F4SE::SerializationInterface* serial)
{
    if (unreadable) {
        if (serial->OpenRecord(kSaveTag, unreadable->first))
            serial->WriteRecordData(unreadable->second.data(), static_cast<std::uint32_t>(unreadable->second.size()));
        return;
    }
    const auto encoded = Encode(settlements);
    if (encoded.empty()) return;
    const auto bytes = encoded.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    if (!serial->OpenRecord(kSaveTag, kRecordVersion) || !serial->WriteRecordData(bytes.data(), static_cast<std::uint32_t>(bytes.size())))
        spdlog::error("workshop layers: failed to save");
}

bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length)
{
    if (type != kSaveTag) return false;
    if (length > kMaxRecordBytes) {
        spdlog::error("workshop layers: record ({} bytes) damaged; dropped", length);
        return true;
    }
    std::string bytes(length, '\0');
    const auto read = serial->ReadRecordData(bytes.data(), length);
    const auto resolve = [serial](std::uint32_t id) { return serial->ResolveFormID(id).value_or(0); };
    auto decoded = version == kRecordVersion && read == length ? Decode(nlohmann::json::parse(bytes, nullptr, false), resolve) : std::nullopt;
    if (decoded) settlements = std::move(*decoded);
    else {
        // Written back unchanged on the next save, never replaced.
        spdlog::error("workshop layers: record (version {}, {} bytes) unreadable; kept unchanged", version, length);
        unreadable = std::pair{version, std::move(bytes)};
    }
    return true;
}

void Revert()
{
    settlements.clear();
    unreadable.reset();
    hidden.clear();
    disabled.clear();
    bench = {};
}
}
