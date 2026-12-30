#include "fusionframework/Game.h"

#include "PatchRuntime.h"
#include "PeopleCrashes.h"
#include "PeopleCrashesRules.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <mutex>
#include <unordered_set>

// docs/fixes/people-crashes.md
namespace fusionfixes::peoplecrashes {
    namespace {
        namespace ids = fusionframework::ids::PeopleCrashes;

        REL::Trampoline g_trampoline{ "FusionFixes_PeopleCrashes" };

        std::uintptr_t Address(const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); }

        bool Calls(std::uintptr_t a_site, const REL::VariantID& a_target)
        {
            return scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(a_site), a_site, Address(a_target));
        }

        bool FirstTime(const void* a_cause)
        {
            static std::mutex lock;
            static std::unordered_set<const void*> seen;
            const std::scoped_lock guard{ lock };
            return seen.insert(a_cause).second;
        }

        // The last plugin that changes the record, whose data the game uses.
        std::string Name(const RE::TESForm* a_form)
        {
            const auto* file = a_form ? a_form->GetFile() : nullptr;
            return std::format("{:08X} ({})", a_form ? a_form->GetFormID() : 0, file ? file->GetFilename() : "no plugin");
        }

        using CreateClothFn = void* (*)(RE::NiAVObject&, const char*, const RE::NiTransform&, RE::NiAVObject*);
        CreateClothFn g_createCloth = nullptr;

        // A head is built in the background; when its actor has lost its 3D by then, the cloth of the hair gets no bones and the
        // engine reads the missing set. AttachHeadHelper drops such a head a few lines later and takes "no cloth" for an answer.
        void* CreateHairCloth(RE::NiAVObject& a_hair, const char* a_model, const RE::NiTransform& a_transform, RE::NiAVObject* a_body)
        {
            if (a_body)
                return g_createCloth(a_hair, a_model, a_transform, a_body);
            if (FirstTime(&g_createCloth))
                spdlog::info("people crashes: no cloth for a head whose actor has no body any more ({})", a_model ? a_model : "?");
            return nullptr;
        }

        // Body part data may leave a limb without an actor value. The limb explosion that follows copes with that.
        void SpendLimb(RE::Actor* a_actor, const RE::ActorValueInfo* a_value)
        {
            if (a_value) {
                a_actor->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, *a_value, a_actor->GetActorValue(*a_value));
                return;
            }
            if (FirstTime(a_actor->race))
                spdlog::warn("people crashes: the torso of race {} explodes but has no actor value; the game reads it when a script kills one",
                    Name(a_actor->race));
        }

        const RE::BGSBodyPart* WearerPart(const RE::BGSBodyPartData* a_frame, const RE::ActorValueInfo* a_value, const RE::BGSBodyPartData* a_wearer)
        {
            using ByValue = const RE::BGSBodyPart* (*)(const RE::BGSBodyPartData*, const RE::ActorValueInfo*);
            using ByLimb = const RE::BGSBodyPart* (*)(const RE::BGSBodyPartData*, std::uint32_t);
            static const REL::Relocation<ByValue> byValue{ ids::GetBodyPartByValue };
            static const REL::Relocation<ByLimb> byLimb{ ids::GetBodyPartByLimb };
            const auto* frame = byValue(a_frame, a_value);
            const auto* part = frame ? byLimb(a_wearer, frame->data.type) : nullptr;
            if (part && part->data.actorValue)
                return part;
            const auto* fault = frame ? a_wearer : a_frame;
            if ((!frame || part) && FirstTime(fault))
                spdlog::warn("people crashes: body part data {} lacks the actor value of a limb that power armor protects", Name(fault));
            return nullptr;
        }

        bool CanRicochet(const RE::Actor* a_target, const RE::TESObjectREFR* a_shooter)
        {
            constexpr std::uint8_t kRicochetChance = 0x2C;
            if (!a_target->HasPerkEntries(kRicochetChance))
                return false;
            if (!a_shooter && FirstTime(&g_trampoline))
                spdlog::info("people crashes: a shot at {:08X} cannot ricochet, its shooter is gone", a_target->GetFormID());
            return a_shooter != nullptr;
        }

        using GetMainEffectFn = RE::EffectSetting* (*)(RE::MagicItem*);
        GetMainEffectFn g_getMainEffect = nullptr;

        // For an aimed item the game takes only effects with a projectile, and most of its 24 readers use the answer
        // unchecked. Without one, the item answers like any other item: its readers cope with an effect that has no projectile.
        RE::EffectSetting* GetMainEffect(RE::MagicItem* a_item)
        {
            constexpr int kAimed = 2;
            constexpr std::uint32_t kLeftOut = 1u << 24;
            if (auto* effect = g_getMainEffect(a_item); effect || static_cast<int>(a_item->GetDelivery()) != kAimed)
                return effect;
            static const REL::Relocation<float (*)(const RE::EffectItem*, RE::Actor*)> cost{ fusionframework::ids::Magic::EffectItemGetCost };
            const auto& effects = a_item->listOfEffects;
            const auto main = MainEffect(
                effects.size(), [&](std::uint32_t i) { return cost(effects[i], nullptr); },
                [&](std::uint32_t i) { return (effects[i]->effectSetting->data.flags.underlying() & kLeftOut) != 0; });
            if (!main)
                return nullptr;
            // Kept where the game keeps its own answer, so it is worked out and logged once.
            a_item->avEffectSetting = effects[*main]->effectSetting;
            spdlog::warn("people crashes: aimed spell or enchantment {} has no projectile in any effect", Name(a_item));
            return a_item->avEffectSetting;
        }

        template <std::size_t N, std::size_t A, class F>
        bool WriteCall(std::string_view a_feature, std::uintptr_t a_site, const std::array<std::uint8_t, A>& a_arguments, F a_function)
        {
            const auto stub = g_trampoline.allocate_branch5(reinterpret_cast<std::uintptr_t>(a_function));
            const auto code = CallWith<N>(a_arguments, a_site, stub);
            if (code && REL::WriteSafeData(a_site, *code))
                return true;
            spdlog::error("{} not installed: could not write the call", a_feature);
            return false;
        }

        void InstallHairCloth(bool a_og)
        {
            const auto site = Address(ids::AttachHeadCloth) + (a_og ? ids::kHeadClothCallOg : ids::kHeadClothCallNg);
            if (!Calls(site, fusionframework::ids::ObjectCloth::CreateClothFor3d)) {
                spdlog::warn("people crashes (hair cloth) unchanged: no call to CreateClothFor3d at {:X}; jump owner={}", site, JumpOwner(site));
                return;
            }
            g_createCloth = reinterpret_cast<CreateClothFn>(Address(fusionframework::ids::ObjectCloth::CreateClothFor3d));
            g_trampoline.write_call<5>(site, &CreateHairCloth);
        }

        void InstallSpendLimb(bool a_og)
        {
            constexpr std::string_view feature = "people crashes (exploding torso)";
            const auto site = Address(ids::KillHelper) + kSpendLimb;
            if (VerifySite(feature, site, a_og ? kSpendLimbOg : kSpendLimbNg))
                WriteCall<kSpendLimbOg.size()>(feature, site, kSpendLimbArguments, &SpendLimb);
        }

        void InstallWearerPart()
        {
            constexpr std::string_view feature = "people crashes (power armor)";
            const auto site = Address(ids::GetPowerArmorConditionProtectedByArmor) + kWearerPart;
            if (!VerifySite(feature, site + kWearerPartMiddle, kWearerPartBytes))
                return;
            if (!Calls(site, ids::GetBodyPartByValue) || !Calls(site + kWearerPartLimbCall, ids::GetBodyPartByLimb)) {
                spdlog::warn("{} unchanged: {:X} does not call GetBodyPart twice", feature, site);
                return;
            }
            WriteCall<kWearerPartSize>(feature, site, kWearerPartArguments, &WearerPart);
        }

        void InstallRicochet(bool a_og)
        {
            constexpr std::string_view feature = "people crashes (ricochet)";
            const auto site = Address(ids::ProcessImpacts) + (a_og ? kRicochetOg : kRicochetNg);
            if (VerifySite(feature, site, a_og ? kRicochetBytesOg : kRicochetBytesNg))
                WriteCall<kRicochetSize>(feature, site, a_og ? kRicochetArgumentsOg : kRicochetArgumentsNg, &CanRicochet);
        }

        void InstallMainEffect(bool a_og)
        {
            constexpr std::string_view feature = "people crashes (aimed spells)";
            constexpr std::array<std::uint8_t, 14> kEntryOg{ 0x40, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x83, 0xB9, 0xB8, 0x00, 0x00, 0x00, 0x00 };
            constexpr std::array<std::uint8_t, 14> kEntryNg{ 0x40, 0x56, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0x81, 0xB8, 0x00, 0x00, 0x00, 0x48 };
            const auto entry = Address(ids::GetAVEffect);
            if (VerifySite(feature, entry, a_og ? kEntryOg : kEntryNg))
                fusionframework::hooks::Install(fusionframework::hooks::Hook{ entry, reinterpret_cast<void*>(&GetMainEffect),
                    reinterpret_cast<void**>(&g_getMainEffect) }, feature);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("people crashes");
        if (!og)
            return;
        g_trampoline.create(64);
        InstallHairCloth(*og);
        InstallSpendLimb(*og);
        InstallWearerPart();
        InstallRicochet(*og);
        InstallMainEffect(*og);
        spdlog::info("people crashes: hair cloth, limbs without a value, ricochets and aimed spells checked");
    }
}
