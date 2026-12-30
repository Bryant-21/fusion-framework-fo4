#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/ModelSwapRules.h"
#include "fusionframework/PluginCatalog.h"
#include "ModelSwap.h"
#include "../GameIDs.h"

#include <RE/B/BGSObjectInstanceExtra.h>

// While a skin OMOD is attached, every mesh the weapon or armor loads through
// BSModelDB::Demand, Request or the queued AddRequest whose path the skin lists loads its replacement instead. The
// context is thread-local because instance 3D is built on loader threads as well as the main thread. Armor skins swap the
// ARMO world model, so a dropped backpack and its workbench and inventory previews load the attached skin's ground model.
namespace fusionframework::modelswap {
namespace {
std::vector<Skin> skins;
std::unordered_map<RE::TESFormID, const Models*> modelsByMod;
std::unordered_map<RE::TESFormID, const Models*> modelsByPaint;

void Add(Active& next, const RE::BGSObjectInstanceExtra* extra)
{
    if (!extra || !extra->values) return;
    for (const auto& mod : extra->GetIndexData()) {
        if (mod.disabled || next.count == next.models.size()) continue;
        if (const auto found = modelsByMod.find(mod.objectID); found != modelsByMod.end())
            next.models[next.count++] = found->second;
    }
}

using Demand_t = std::uint32_t (*)(const char*, void*, const void*);
using Request_t = std::uint32_t (*)(const char*, void*, const void*, std::uint32_t);
using RequestHandles_t = void (*)(void*);
using QueuedAddRequest_t = std::uintptr_t (*)(void*, const char*, const void*);
using QueueModels_t = void (*)(void*);
using Load3D_t = RE::NiAVObject* (*)(RE::TESObjectREFR*, bool);
using ExistsIn_t = bool (*)(const char*);
using LoadAndAttach3D_t = std::uint32_t (*)(const RE::BGSObjectInstanceExtra*, RE::NiNode*, const void*,
    RE::TESObjectREFR*, void*, bool, const RE::TBO_InstanceData*, bool);
using Attach3D_t = std::uint32_t (*)(const RE::BGSObjectInstanceExtra*, void*);
using LoadAndAttachAddOn_t = RE::NiAVObject* (*)(RE::TESModel*, std::uint32_t, RE::TESObjectREFR*,
    RE::BSTSmartPointer<RE::BipedAnim>*, RE::NiAVObject*);
Demand_t originalDemand{};
Request_t originalRequest{};
RequestHandles_t originalRequestHandles{};
QueuedAddRequest_t originalQueuedAddRequest{};
QueueModels_t originalQueueModels{};
Load3D_t originalLoad3D{};
LoadAndAttach3D_t originalLoadAndAttach3D{};
Attach3D_t originalAttach3D{};
LoadAndAttachAddOn_t originalLoadAndAttachAddOn{};

const char* Replacement(std::span<const Models* const> models, const char* path)
{
    const auto* replacement = FindReplacement(models, path ? path : "");
    if (!replacement) return nullptr;
    static const REL::Relocation<ExistsIn_t> exists{ ids::ModelSwap::ModelExistsIn };
    return exists(replacement->c_str()) ? replacement->c_str() : nullptr;
}

const char* Swapped(const char* path)
{
    const auto& active = ActiveModels();
    if (!active.count) return path;
    const auto* replacement = Replacement({active.models.data(), active.count}, path);
    return replacement ? replacement : path;
}

std::uint32_t Demand(const char* path, void* handle, const void* args)
{
    return originalDemand(Swapped(path), handle, args);
}

std::uint32_t Request(const char* path, void* handle, const void* args, std::uint32_t priority)
{
    return originalRequest(Swapped(path), handle, args, priority);
}

std::uintptr_t QueuedAddRequest(void* queue, const char* path, const void* args)
{
    return originalQueuedAddRequest(queue, Swapped(path), args);
}

bool HasSkinnableModel(const RE::TESObjectREFR* ref)
{
    const auto* base = ref ? ref->GetObjectReference() : nullptr;
    return base && (base->GetFormType() == RE::ENUM_FORM_ID::kWEAP || base->GetFormType() == RE::ENUM_FORM_ID::kARMO);
}

Active InstanceSkins(const RE::TESObjectREFR& ref)
{
    Active result;
    if (ref.extraList) Add(result, ref.extraList->GetByType<RE::BGSObjectInstanceExtra>());
    return result;
}

// Previews queue the base and attachment handles before Load3D, bypassing its swap scope.
void RequestHandles(void* task)
{
    constexpr std::size_t TempReferenceOffset = 0xE0;
    const auto* ref = *reinterpret_cast<RE::TESObjectREFR* const*>(static_cast<const std::byte*>(task) + TempReferenceOffset);
    if (!HasSkinnableModel(ref)) return originalRequestHandles(task);
    Scope scope{InstanceSkins(*ref)};
    originalRequestHandles(task);
}

// A weapon or armor ref's own mesh loads outside the attachment scopes. Inventory, Pip-Boy and workbench
// previews build their temporary ref with Load3D, which demands the base mesh, so a skin that only
// swaps the base mesh (every fishing rod skin) needs this scope. The preview gives that ref a temporary static as its
// base when the weapon has a first-person mesh, so the base's form type cannot rule a skin out here.
RE::NiAVObject* Load3D(RE::TESObjectREFR* ref, bool background)
{
    Scope scope{InstanceSkins(*ref)};
    return originalLoad3D(ref, background);
}

// The queued ref's handle; AE 1.11.x QueueModels reads the same offset.
constexpr std::size_t QueuedReferenceHandleOffset = 0x308;

// Placed and dropped weapons and armor queue their base mesh through BSModelDB::QueuedHandles::AddRequest.
void QueueModels(void* queued)
{
    const auto& handle = *reinterpret_cast<const RE::ObjectRefHandle*>(static_cast<std::byte*>(queued) + QueuedReferenceHandleOffset);
    const auto ref = handle.get();
    if (!HasSkinnableModel(ref.get())) return originalQueueModels(queued);
    Scope scope{InstanceSkins(*ref)};
    originalQueueModels(queued);
}

std::uint32_t LoadAndAttach3D(const RE::BGSObjectInstanceExtra* extra, RE::NiNode* parent, const void* args,
    RE::TESObjectREFR* owner, void* handles, bool firstPerson, const RE::TBO_InstanceData* instance, bool hiRes)
{
    Active next;
    Add(next, extra);
    Scope scope{next};
    return originalLoadAndAttach3D(extra, parent, args, owner, handles, firstPerson, instance, hiRes);
}

std::uint32_t Attach3D(const RE::BGSObjectInstanceExtra* extra, void* queue)
{
    Active next;
    Add(next, extra);
    Scope scope{next};
    return originalAttach3D(extra, queue);
}

// The equipped stack of `form` that carries a catalogued skin, read under the inventory lock.
Active EquippedSkins(RE::Actor& actor, const RE::TESBoundObject* form)
{
    Active result;
    auto* inventory = actor.inventoryList;
    if (!inventory) return result;
    RE::BSAutoReadLock lock{inventory->rwLock};
    for (auto& item : inventory->data) {
        if (!item.object || (form ? item.object != form : item.object->GetFormType() != RE::ENUM_FORM_ID::kARMO)) continue;
        for (auto* stack = item.stackData.get(); stack; stack = stack->nextStack.get()) {
            if (!stack->IsEquipped() || !stack->extra) continue;
            Add(result, stack->extra->GetByType<RE::BGSObjectInstanceExtra>());
            if (form || result.count) return result;
        }
    }
    return result;
}

// The weapon's own mesh loads here, before AttachModsForBipedObject finds the equipped stack's mods.
Active EquippedWeaponSkins(RE::BipedAnim& biped, std::uint32_t slot)
{
    if (slot >= static_cast<std::uint32_t>(RE::BIPED_OBJECT::kTotal)) return {};
    auto* weapon = biped.object[slot].parent.object;
    if (!weapon || weapon->GetFormType() != RE::ENUM_FORM_ID::kWEAP) return {};
    const auto actor = biped.actorRef.get();
    auto* asActor = actor ? actor->As<RE::Actor>() : nullptr;
    return asActor ? EquippedSkins(*asActor, static_cast<RE::TESBoundObject*>(weapon)) : Active{};
}

RE::NiAVObject* LoadAndAttachAddOn(RE::TESModel* model, std::uint32_t slot, RE::TESObjectREFR* requester,
    RE::BSTSmartPointer<RE::BipedAnim>* biped, RE::NiAVObject* object)
{
    auto next = biped && biped->get() ? EquippedWeaponSkins(*biped->get(), slot) : Active{};
    Scope scope{next};
    return originalLoadAndAttachAddOn(model, slot, requester, biped, object);
}

void LoadCatalog()
{
    std::vector<nlohmann::json> documents;
    for (auto& document : catalog::LoadDocuments("FusionFramework", "ModelSwaps")) documents.push_back(std::move(document.json));
    if (documents.empty()) return;
    try { skins = ParseCatalog(documents); }
    catch (const std::exception& error) {
        spdlog::error("model swaps: catalog rejected: {}", error.what());
        return;
    }
    std::size_t unresolved{};
    for (const auto& skin : skins) {
        auto* form = forms::LookupForm(skin.objectID, skin.plugin);
        if (form && form->As<RE::BGSMod::Attachment::Mod>()) modelsByMod.emplace(form->GetFormID(), &skin.models);
        else if (form && form->As<RE::BGSMaterialSwap>()) modelsByPaint.emplace(form->GetFormID(), &skin.models);
        else ++unresolved;
    }
    spdlog::info("model swaps: {} skins, {} paints, {} unresolved", modelsByMod.size(), modelsByPaint.size(), unresolved);
}
}

extern "C" __declspec(dllexport) const char* FusionFramework_PaintModel(std::uint32_t paint, const char* original)
{
    const auto found = modelsByPaint.find(paint);
    return found == modelsByPaint.end() ? nullptr : Replacement({&found->second, 1}, original);
}

// For a plugin that builds its own copy of a weapon: the item's own mesh, which loads outside the hooked scopes.
extern "C" __declspec(dllexport) const char* FusionFramework_SkinnedModel(const RE::BGSObjectInstanceExtra* mods, const char* original)
{
    Active skins;
    Add(skins, mods);
    return Replacement({skins.models.data(), skins.count}, original);
}

void Install()
{
    static bool installed{};
    if (installed) return;
    installed = true;
    LoadCatalog();
    if (modelsByMod.empty()) return;
    // Model requests only swap inside a weapon's or armor's loading scope.
    using hooks::Hook;
    const std::array<Hook, 6> sceneHooks{{
        {ids::ModelSwap::LoadAndAttach3D, reinterpret_cast<void*>(&LoadAndAttach3D),
            reinterpret_cast<void**>(&originalLoadAndAttach3D)},
        {ids::ModelSwap::Attach3D, reinterpret_cast<void*>(&Attach3D), reinterpret_cast<void**>(&originalAttach3D)},
        {ids::ModelSwap::LoadAndAttachAddOn, reinterpret_cast<void*>(&LoadAndAttachAddOn),
            reinterpret_cast<void**>(&originalLoadAndAttachAddOn)},
        {ids::ModelSwap::PreviewRequestHandles, reinterpret_cast<void*>(&RequestHandles),
            reinterpret_cast<void**>(&originalRequestHandles)},
        {ids::ModelSwap::ModelRequest, reinterpret_cast<void*>(&Request), reinterpret_cast<void**>(&originalRequest)},
        {RE::ID::BSModelDB::Demand1, reinterpret_cast<void*>(&Demand), reinterpret_cast<void**>(&originalDemand)},
    }};
    if (!hooks::Install(sceneHooks, "model swaps")) {
        spdlog::error("model swaps: hooks unavailable on this runtime; skins keep the base meshes");
        modelsByMod.clear();
        return;
    }
    REL::Relocation<std::uintptr_t> referenceTable{ RE::VTABLE::TESObjectREFR[0] };
    originalLoad3D = reinterpret_cast<Load3D_t>(referenceTable.write_vfunc(0x86, Load3D));
    if (!hooks::Install(Hook{ids::ModelSwap::ModelQueuedAddRequest,
            reinterpret_cast<void*>(&QueuedAddRequest), reinterpret_cast<void**>(&originalQueuedAddRequest)},
            "model swaps")) {
        spdlog::error("model swaps: queued-load hook unavailable; placed weapons and armor keep the base meshes");
        return;
    }
    REL::Relocation<std::uintptr_t> queuedTable{ RE::VTABLE::QueuedReference[0] };
    originalQueueModels = reinterpret_cast<QueueModels_t>(queuedTable.write_vfunc(0x16, QueueModels));
}

// The first worn build after a save load leaves a skinned backpack's layout at the actor root (bag at the hips, parts
// missing); a re-equip builds it right, so the player's 3D is rebuilt once after load when worn armor carries a skin.
void OnGameLoaded()
{
    if (modelsByMod.empty()) return;
    auto* player = RE::PlayerCharacter::GetSingleton();
    if (!player || !EquippedSkins(*player, nullptr).count) return;
    spdlog::info("model swaps: rebuilding the player's 3D after load for skinned worn armor");
    player->Reset3D(false, 0, true, 0);
}
}
