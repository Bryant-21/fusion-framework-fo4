#include "fusionframework/Game.h"
#include "fusionframework/FormLookup.h"

#include "../GameIDs.h"
#include "../tes/ConvertedPlugins.h"
#include "Mannequins.h"
#include "PatchRuntime.h"

#include <RE/B/BipedAnim.h>
#include <RE/G/GameScript.h>
#include <RE/T/TESObjectARMA.h>
#include <RE/T/TESObjectARMO.h>
#include <RE/T/TESRace.h>

#include <algorithm>

// Mannequins of a Fallout 76 conversion are people of Fallout 4's armor rack race. What makes Fallout 4's own rack a thing to
// dress, its script and its keywords, was missing, so they were people to talk to; the wooden skin had no slot for its head;
// and clothes that show bare hands put human ones on them, because a rack wears everything a human can.
namespace fusionfixes::mannequins {
namespace {
constexpr auto kGame = "Fallout4.esm", kRackPlugin = "DLCworkshop02.esm";
constexpr std::uint32_t kRackRace = 0x0008AB, kRackPerson = 0x0008B3;
constexpr std::array<std::uint32_t, 3> kBareHands{ 0x000D6C, 0x01D980, 0x0316C7 };
constexpr std::uint32_t kHandSlots = 1u << 4 | 1u << 5;
constexpr std::size_t kScriptTemplate = 9;

using AddToBiped = void (*)(RE::TESObjectARMA*, const RE::BGSObjectInstanceT<RE::TESObjectARMO>&, const RE::BSTSmartPointer<RE::BipedAnim>&, RE::SEX);
AddToBiped original{};
const RE::TESRace* rackRace{};
std::array<const RE::TESForm*, kBareHands.size()> bareHands{};

bool IsMannequin(const RE::TESNPC& npc)
{
    const auto* race = npc.GetFormRace();
    return race && (race == rackRace || race->armorParentRace == rackRace);
}

RE::TESObjectARMA* OwnHands(const RE::TESNPC& npc)
{
    const auto* skin = npc.formSkin ? npc.formSkin : npc.GetFormRace()->formSkin;
    if (!skin) return nullptr;
    const auto hands = std::ranges::find_if(skin->modelArray, [](const auto& entry) {
        return entry.armorAddon && entry.armorAddon->bipedModelData.bipedObjectSlots == kHandSlots;
    });
    return hands == skin->modelArray.end() ? nullptr : hands->armorAddon;
}

void WearPart(RE::TESObjectARMA* part, const RE::BGSObjectInstanceT<RE::TESObjectARMO>& armor, const RE::BSTSmartPointer<RE::BipedAnim>& biped, RE::SEX sex)
{
    if (biped && std::ranges::contains(bareHands, part)) {
        const auto wearer = biped->actorRef.get();
        const auto* base = wearer ? wearer->GetObjectReference() : nullptr;
        const auto* npc = base ? base->As<RE::TESNPC>() : nullptr;
        if (npc && IsMannequin(*npc))
            if (auto* own = OwnHands(*npc)) part = own;
    }
    original(part, armor, biped, sex);
}

void GiveHeadSlot(RE::TESObjectARMO& skin)
{
    auto& slots = skin.bipedModelData.bipedObjectSlots;
    for (const auto& entry : skin.modelArray)
        if (const auto* part = entry.armorAddon; part && part->GetFormRace() == rackRace && !(slots & part->bipedModelData.bipedObjectSlots))
            slots |= part->bipedModelData.bipedObjectSlots;
}

void ActAsRack(RE::TESNPC& npc, RE::TESNPC& rack)
{
    npc.actorData.templateUseFlags.set(RE::ACTOR_BASE_DATA::TEMPLATE_USE_FLAG::kScript);
    if (npc.templateForms)
        npc.templateForms[kScriptTemplate] = &rack;
    else if (!npc.baseTemplateForm)
        npc.baseTemplateForm = &rack;
    for (auto* keyword : std::span{ rack.keywords, rack.numKeywords })
        if (keyword && !npc.HasKeyword(keyword)) npc.AddKeyword(keyword);
}
}

void Install()
{
    auto* data = RE::TESDataHandler::GetSingleton();
    rackRace = fusionframework::forms::LookupForm<RE::TESRace>(kRackRace, kRackPlugin);
    auto* rack = fusionframework::forms::LookupForm<RE::TESNPC>(kRackPerson, kRackPlugin);
    if (!data || !rackRace || !rack) return;
    std::vector<RE::TESNPC*> mannequins;
    for (auto* npc : data->GetFormArray<RE::TESNPC>())
        if (const auto* file = npc ? npc->GetFile(0) : nullptr; file && IsMannequin(*npc) && fusionframework::tes::IsConvertedPlugin(*file))
            mannequins.push_back(npc);
    if (mannequins.empty()) return;

    for (auto* npc : mannequins) {
        ActAsRack(*npc, *rack);
        if (npc->formSkin) GiveHeadSlot(*npc->formSkin);
    }
    // The game hands scripts down from templates once, before this. One asks the next, so all of them need theirs set first.
    const auto* game = RE::GameVM::GetSingleton();
    if (const auto vm = game ? game->GetVM() : nullptr) {
        using ResolveTemplate = void (*)(RE::BSScript::ObjectBindPolicy*, std::size_t);
        static REL::Relocation<ResolveTemplate> resolve{ fusionframework::ids::Mannequins::ResolveScriptTemplate };
        auto& handles = vm->GetObjectHandlePolicy();
        for (auto* npc : mannequins)
            resolve(&vm->GetObjectBindPolicy(), handles.GetHandleForObject(std::to_underlying(RE::TESNPC::FORM_ID), npc));
    }
    spdlog::info("mannequins: {} converted ones work like Fallout 4's armor rack", mannequins.size());

    std::ranges::transform(kBareHands, bareHands.begin(), [](auto id) { return fusionframework::forms::LookupForm(id, kGame); });
    const auto og = VerifiedRuntime("mannequin hands");
    if (!og) return;
    constexpr std::array<std::uint8_t, 20> kOldEntry{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30 };
    constexpr std::array<std::uint8_t, 20> kNewEntry{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x41, 0x54, 0x41, 0x55 };
    const auto site = REL::Relocation<std::uintptr_t>{ fusionframework::ids::Mannequins::AddToBiped }.address();
    if (VerifySite("mannequin hands", site, *og ? kOldEntry : kNewEntry))
        fusionframework::hooks::Install({ site, reinterpret_cast<void*>(&WearPart), reinterpret_cast<void**>(&original) }, "mannequin hands");
}
}
