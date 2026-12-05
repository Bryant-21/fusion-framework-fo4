#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/PipboyModelRules.h"
#include "fusionframework/PipboyModels.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionframework/PluginCatalog.h"
#include "GameIDs.h"
#include "fusionui/GameStyle.h"

#include <atomic>
#include <chrono>
#include <format>
#include <mutex>

// Moved from Tales (PipboyModel.cpp, in-game proven with the FO76 Pip-Boy 2000) and generalised to any number of
// catalog models. A model is an OMOD on the vanilla Pip-Boy that sets its AddonIndex; the instance may carry an
// actor keyword K. The 1st-person Pip-Boy arm graph is picked from the player's actor keywords, which never include
// worn items, and only when PlayerCharacter::SetAnimationGraphManagerImpl sets the graph up. So K is mirrored onto
// the player and the role-4 subgraph is released and requested again exactly as that function does it. Every later
// engine rebuild (load, power armor exit) then picks the same graph on its own.

namespace fusionframework::pipboy {
namespace {
using Clock = std::chrono::steady_clock;
using Handles = RE::BSTSmallArray<RE::SubgraphHandle, 2>;

constexpr std::uint32_t kPipboyArmor{0x021B3B};
constexpr std::uint32_t kPipboyRole{4};
constexpr std::uint32_t kAddonIndexProperty{7};
constexpr auto kPoll = std::chrono::milliseconds(250);
// The worn slot follows an equip or a workbench edit a few frames late.
constexpr auto kSettle = std::chrono::seconds(2);
// TESObjectARMA male/female priority bytes; BipedAnim::SetBipedPart reads them there on OG and AE.
constexpr std::size_t kAddonPriority{0x40};

// Stack layouts SetAnimationGraphManagerImpl builds for the call: an empty BSScrapArray of target
// keywords and a BSTSmallArray<SubgraphIdentifier, 2> the engine fills and the caller discards.
struct TargetKeywords {
    void* allocator{};
    void* data{};
    std::uint32_t capacity{};
    std::uint32_t pad{};
    std::uint32_t size{};
    std::uint32_t pad2{};
};
static_assert(sizeof(TargetKeywords) == 0x20);

struct SubgraphIds {
    static constexpr std::uint32_t kLocal{0x80000000};
    std::uint32_t capacity{kLocal};
    std::uint32_t pad{};
    void* storage[2]{};
    std::uint32_t size{};
    std::uint32_t pad2{};
};
static_assert(sizeof(SubgraphIds) == 0x20);

using Request = bool (*)(RE::Actor*, RE::BSAnimationGraphManager*, const std::uint32_t*, const TargetKeywords*,
                         const std::int32_t*, Handles*, SubgraphIds*);
using Release = void (*)(RE::Actor*, Handles*, bool);
using EquipSource = RE::BSTEventSource<RE::TESEquipEvent>* (*)();

struct Model {
    std::string id;
    std::string style;
    std::uint16_t addonIndex{};
    RE::BGSKeyword* actorKeyword{};
};

std::vector<Model> models;
bool installed{};
bool disabled{};
bool loaded{};
std::atomic<bool> triggered{};
bool deferred{};
Clock::time_point dirtyUntil{};
Clock::time_point nextPoll{};
DecisionLog decisions;
std::mutex fittedLock;
Fitted fitted;

template <class T>
T* Resolve(const catalog::FormKey& key)
{
    return forms::LookupForm<T>(key.id, key.plugin);
}

std::string Describe(const catalog::FormKey& key) { return std::format("{:06X}:{}", key.id, key.plugin); }

void Trigger() { triggered = true; }

bool IsPipboySlot(std::uint32_t formID)
{
    const auto* armor = RE::TESForm::GetFormByID<RE::TESObjectARMO>(formID);
    return armor && (armor->bipedModelData.bipedObjectSlots & (1u << std::to_underlying(RE::BIPED_OBJECT::kPipboy)));
}

class EquipWatch final : public RE::BSTEventSink<RE::TESEquipEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::TESEquipEvent& a_event, RE::BSTEventSource<RE::TESEquipEvent>*) override
    {
        if (a_event.actor.get() == RE::PlayerCharacter::GetSingleton() && IsPipboySlot(a_event.baseObject)) Trigger();
        return RE::BSEventNotifyControl::kContinue;
    }
};

class MenuWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
public:
    RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event,
                                          RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
    {
        if (!a_event.opening && a_event.menuName == "ExamineMenu") Trigger();
        return RE::BSEventNotifyControl::kContinue;
    }
};

EquipWatch equipWatch;
MenuWatch menuWatch;

// ---- data load: wire the catalog into the Pip-Boy ----

std::uint16_t AddonIndexFor(RE::TESObjectARMO& pipboy, RE::TESObjectARMA* addon)
{
    std::uint16_t next = 0;
    for (const auto& entry : pipboy.modelArray) {
        // An older plugin may still override the Pip-Boy with this addon; keep its index.
        if (entry.armorAddon == addon) return entry.index;
        next = std::max<std::uint16_t>(next, entry.index + 1);
    }
    pipboy.modelArray.push_back({next, addon});
    return next;
}

// Base forms aren't saved, so this runs on every data load, before any save builds a biped.
void RaisePriority(const RE::TESObjectARMO& pipboy, RE::TESObjectARMA* addon, std::string_view id)
{
    const RE::TESObjectARMA* incumbent{};
    for (const auto& entry : pipboy.modelArray)
        if (entry.index == 0 && entry.armorAddon) incumbent = entry.armorAddon;
    if (!incumbent || incumbent == addon) return;
    const auto* low = reinterpret_cast<const std::uint8_t*>(incumbent) + kAddonPriority;
    auto* high = reinterpret_cast<std::uint8_t*>(addon) + kAddonPriority;
    const auto male = PriorityOver(low[0], high[0]);
    const auto female = PriorityOver(low[1], high[1]);
    if (!male || !female) {
        spdlog::error("pipboy models: {}: the index-0 addon priority {}/{} leaves no room above it; its mesh can't show", id,
                      low[0], low[1]);
        return;
    }
    high[0] = *male;
    high[1] = *female;
}

bool SetAddonIndex(RE::BGSMod::Attachment::Mod& omod, std::uint16_t index)
{
    // Mod::GetData has no AE address (inlined there); the Container base holds the same property list.
    RE::BGSMod::Container::Data data{};
    static_cast<const RE::BGSMod::Container&>(omod).GetData(&data);
    for (std::uint32_t i = 0; i < data.propertyModCount; ++i) {
        auto& property = data.propertyMods[i];
        if (property.target != kAddonIndexProperty || property.type != RE::BGSMod::Property::TYPE::kInt) continue;
        property.data.mm.min.i = index;
        return true;
    }
    return false;
}

template <RE::KeywordType Type>
std::vector<RE::BGSKeyword*> Keywords(const RE::BGSTypedKeywordValueArray<Type>& values)
{
    std::vector<RE::BGSKeyword*> out;
    for (std::uint32_t i = 0; i < values.size; ++i)
        if (auto* keyword = RE::detail::BGSKeywordGetTypedKeywordByIndex(Type, values.array[i].keywordIndex)) out.push_back(keyword);
    return out;
}

void WireModel(RE::TESObjectARMO& pipboy, RE::BGSKeyword* slot, const ModelEntry& entry)
{
    auto* addon = Resolve<RE::TESObjectARMA>(entry.addon);
    auto* omod = Resolve<RE::BGSMod::Attachment::Mod>(entry.omod);
    auto* keyword = entry.actorKeyword ? Resolve<RE::BGSKeyword>(*entry.actorKeyword) : nullptr;
    auto* paint = entry.paintAttachPoint ? Resolve<RE::BGSKeyword>(*entry.paintAttachPoint) : nullptr;
    if (!addon || !omod || (entry.actorKeyword && !keyword) || (entry.paintAttachPoint && !paint)) {
        spdlog::warn("pipboy models: {} skipped: a form is not loaded (addon {}, mod {})", entry.id, Describe(entry.addon),
                     Describe(entry.omod));
        return;
    }
    const auto index = AddonIndexFor(pipboy, addon);
    if (!SetAddonIndex(*omod, index)) {
        spdlog::error("pipboy models: {} skipped: mod {} sets no AddonIndex (ARMO property 7)", entry.id, Describe(entry.omod));
        return;
    }
    RaisePriority(pipboy, addon, entry.id);
    if (slot) omod->attachPoint.keywordIndex = RE::detail::BGSKeywordGetIndexForTypedKeyword(slot, RE::KeywordType::kAttachPoint);
    if (paint) omod->attachParents.AddKeyword(paint);
    // The workbench offers a mod only when the item carries the mod's target (filter) keywords.
    for (auto* filter : Keywords(omod->filterKeywords))
        if (!pipboy.HasKeyword(filter)) pipboy.AddKeyword(filter);
    models.push_back({entry.id, entry.style, index, keyword});
    spdlog::info("pipboy models: {} ({}) at addon index {}{}", entry.id, entry.name, index, keyword ? ", arm graph keyword" : "");
}

void Wire()
{
    auto* pipboy = forms::LookupForm<RE::TESObjectARMO>(kPipboyArmor, "Fallout4.esm");
    if (!pipboy) return spdlog::error("pipboy models: the vanilla Pip-Boy (021B3B:Fallout4.esm) is missing");
    Catalog merged;
    for (const auto& document : catalog::LoadDocuments("FusionFramework", "PipboyModels"))
        Merge(merged, document.plugin, document.json);
    for (const auto& error : merged.errors) spdlog::error("pipboy models: {}", error);
    if (merged.models.empty()) return;

    auto* slot = merged.slot ? Resolve<RE::BGSKeyword>(*merged.slot) : nullptr;
    if (!slot) spdlog::warn("pipboy models: no loaded catalog names the Model slot; each model keeps its own attach point");
    if (slot && !pipboy->attachParents.HasKeyword(slot)) pipboy->attachParents.AddKeyword(slot);
    for (const auto& key : merged.armorKeywords)
        if (auto* keyword = Resolve<RE::BGSKeyword>(key); keyword && !pipboy->HasKeyword(keyword)) pipboy->AddKeyword(keyword);
    for (const auto& entry : merged.models) WireModel(*pipboy, slot, entry);
}

// ---- runtime: mirror the actor keywords and pick the arm graph again ----

struct WornSlot {
    const RE::TESObjectARMO* armor{};
    const RE::TBO_InstanceData* instance{};
};

// The 3rd-person biped is the actor's own; the 1st-person one only stands in before it exists.
std::optional<WornSlot> ReadWornSlot(const RE::PlayerCharacter& player)
{
    const auto* biped = player.GetBiped(false).get();
    if (!biped) biped = player.GetBiped(true).get();
    if (!biped) return std::nullopt;
    const auto& part = biped->object[std::to_underlying(RE::BIPED_OBJECT::kPipboy)].parent;
    const auto* armor = part.object ? part.object->As<RE::TESObjectARMO>() : nullptr;
    return WornSlot{armor, armor ? part.instanceData.get() : nullptr};
}

void Publish(const WornSlot& slot)
{
    const auto* data = static_cast<const RE::TESObjectARMO::InstanceData*>(slot.instance);
    const auto index = slot.armor && data ? data->index : 0;
    const auto found = std::find_if(models.begin(), models.end(), [&](const Model& m) { return index && m.addonIndex == index; });
    const std::scoped_lock lock{fittedLock};
    fitted = found == models.end() ? Fitted{} : Fitted{found->id, found->style};
    fusionui::gamestyle::SetFittedPipboyStyle(fitted.style);
}

bool HasKeyword(const WornSlot& slot, RE::BGSKeyword* keyword)
{
    if (!slot.armor) return false;
    // With instance data the engine reads the OMOD-applied keyword list instead of the base form's.
    const RE::IKeywordFormBase& keywords = *slot.armor;
    return keywords.HasKeyword(keyword, slot.instance);
}

RE::BSTSmartPointer<RE::BSAnimationGraphManager> GraphManager(RE::PlayerCharacter& player)
{
    RE::BSTSmartPointer<RE::BSAnimationGraphManager> manager;
    static_cast<const RE::IAnimationGraphManagerHolder&>(player).GetAnimationGraphManagerImpl(manager);
    return manager;
}

bool RequestPipboyGraph(RE::PlayerCharacter& player, RE::BSAnimationGraphManager& manager)
{
    static REL::Relocation<Request> request{ids::PipboyModel::RequestAnimationSubGraph};
    static REL::Relocation<Release> release{ids::PipboyModel::ReleaseSubGraph};
    auto& handles = player.pipboyAnimSubGraph;
    if (!handles.empty()) release(&player, &handles, true);
    const TargetKeywords none;
    const std::int32_t priority{};
    SubgraphIds ids;
    const bool requested = request(&player, &manager, &kPipboyRole, &none, &priority, &handles, &ids);
    // More than two matches spill to the engine heap; the few bytes are left rather than freed
    // through an allocator we don't own.
    if (!(ids.capacity & SubgraphIds::kLocal) && ids.storage[0])
        spdlog::warn("pipboy models: {} Pip-Boy subgraphs matched", ids.size);
    return requested;
}

void SetKeyword(RE::PlayerCharacter& player, RE::BGSKeyword* keyword, bool present)
{
    if (present) player.AddKeyword(keyword);
    else player.RemoveKeyword(keyword);
}

bool MenuOpen(std::string_view name)
{
    auto* ui = RE::UI::GetSingleton();
    return ui && ui->GetMenuOpen(name);
}

// Returns false while the answer can't be trusted yet, so the caller keeps checking.
bool Check(RE::PlayerCharacter& player)
{
    if (MenuOpen("LoadingMenu") || !player.Get3D()) return false;
    const auto slot = ReadWornSlot(player);
    if (!slot) return false;
    Publish(*slot);
    const auto* middle = player.currentProcess ? player.currentProcess->middleHigh : nullptr;
    const bool menu = MenuOpen("PipboyMenu") || MenuOpen("PipboyOpeningSequenceMenu");
    const bool powerArmor = RE::PowerArmor::ActorInPowerArmor(player);
    const bool furniture = middle && middle->currentFurniture;

    std::vector<std::pair<RE::BGSKeyword*, bool>> changes;
    for (const auto& model : models) {
        if (!model.actorKeyword) continue;
        const Observed seen{
            .worn = slot->armor != nullptr,
            .instanceHasKeyword = HasKeyword(*slot, model.actorKeyword),
            .playerHasKeyword = player.HasKeyword(model.actorKeyword),
            .pipboyMenuOpen = menu,
            .inPowerArmor = powerArmor,
            .inFurniture = furniture,
        };
        const auto action = Decide(seen);
        if (action == Action::Wait) {
            if (decisions.Changed(action, WaitReason(seen))) spdlog::info("pipboy models: arm graph change waits for {}", WaitReason(seen));
            return false;
        }
        if (action != Action::None) changes.emplace_back(model.actorKeyword, action == Action::AddKeyword);
    }
    if (changes.empty()) {
        if (decisions.Changed(Action::None, "")) spdlog::info("pipboy models: player keywords match the worn Pip-Boy");
        return true;
    }
    const auto manager = GraphManager(player);
    if (!manager) return false;
    for (const auto& [keyword, add] : changes) {
        decisions.Changed(add ? Action::AddKeyword : Action::RemoveKeyword, "");
        spdlog::info("pipboy models: {} {} and re-requesting the arm graph", add ? "adding" : "removing", keyword->GetFormEditorID());
        SetKeyword(player, keyword, add);
    }
    if (RequestPipboyGraph(player, *manager)) return true;
    spdlog::error("pipboy models: the Pip-Boy arm graph was not re-requested; restoring the previous one and turning the bridge off");
    for (const auto& [keyword, add] : changes) SetKeyword(player, keyword, !add);
    RequestPipboyGraph(player, *manager);
    disabled = true;
    return true;
}

void Tick(RE::PlayerCharacter* player, float)
{
    if (!player || !loaded || disabled) return;
    const auto now = Clock::now();
    if (triggered.exchange(false)) dirtyUntil = now + kSettle;
    // A deferred change outlives the settle window: a pausing menu (Vault 76's Pip-Boy pickup) stops this update
    // for longer than the window, and nothing re-triggers once it has passed.
    if ((now >= dirtyUntil && !deferred) || now < nextPoll) return;
    nextPoll = now + kPoll;
    deferred = !Check(*player);
}
}

void Install()
{
    if (installed) return;
    Wire();
    if (models.empty()) return;
    player::OnUpdate(700, &Tick);
    installed = true;
    static REL::Relocation<EquipSource> equipSource{RE::ID::TESEquipEvent::GetEventSource};
    if (auto* source = equipSource()) source->RegisterSink(&equipWatch);
    if (auto* ui = RE::UI::GetSingleton()) ui->RegisterSink<RE::MenuOpenCloseEvent>(&menuWatch);
    spdlog::info("pipboy models: {} model(s) registered; arm graph bridge installed", models.size());
}

void BeforeLoad()
{
    loaded = false;
    deferred = false;
    dirtyUntil = {};
    triggered = false;
}

void AfterLoad()
{
    loaded = true;
    decisions.Reset();
    Trigger();
}

Fitted FittedModel()
{
    const std::scoped_lock lock{fittedLock};
    return fitted;
}
}
