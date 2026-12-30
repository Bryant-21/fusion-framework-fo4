#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"

#include "CrashGuards.h"
#include "CrashGuardsRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::crashguards {
    namespace {
        constexpr std::size_t kCreateClone = 0x1A;

        // The inherited one hands back the same proxy, so two objects would share it. TESObjectREFR::InitHavok makes the
        // copy its own.
        RE::NiObject* NoClone(RE::NiObject*, RE::NiCloningProcess&) { return nullptr; }

        using GetCurrentFurniture = std::uint32_t* (*)(const RE::AIProcess*, std::uint32_t*);
        GetCurrentFurniture g_getCurrentFurniture{};

        // A disabled actor has no AI process. The condition IsCurrentFurnitureRef, which scenes ask of their people every
        // frame, hands it over unchecked.
        std::uint32_t* SeatOrNone(const RE::AIProcess* a_process, std::uint32_t* a_handle)
        {
            if (a_process)
                return g_getCurrentFurniture(a_process, a_handle);
            *a_handle = 0;
            return a_handle;
        }

        using WeaponKeywords = RE::BSScrapArray<const RE::IKeywordFormBase*>;
        void (*g_addWeaponKeywords)(const RE::Actor&, WeaponKeywords&){};
        bool (*g_setGraphManager)(RE::AIProcess*, RE::BSTSmartPointer<RE::BSAnimationGraphManager>&){};

        // A loading thread gives an actor its animations while the main thread unloads the cell and takes the AI process away.
        // The step between these two already copes with that.
        void AddWeaponKeywords(const RE::Actor& a_actor, WeaponKeywords& a_keywords)
        {
            if (a_actor.currentProcess)
                g_addWeaponKeywords(a_actor, a_keywords);
        }

        bool SetGraphManager(RE::AIProcess* a_process, RE::BSTSmartPointer<RE::BSAnimationGraphManager>& a_manager)
        {
            return a_process && g_setGraphManager(a_process, a_manager);
        }

        std::uintptr_t Address(const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); }
    }

    void InstallLooseItemCollision()
    {
        constexpr std::string_view feature = "loose item collision";
        if (!VerifiedRuntime(feature))
            return;
        REL::Relocation<std::uintptr_t> table{ RE::VTABLE::bhkNPCollisionProxyObject[0] };
        const auto slot = reinterpret_cast<const std::uintptr_t*>(table.address())[kCreateClone];
        if (slot != Address(fusionframework::ids::CrashGuards::NiObjectCreateClone)) {
            spdlog::warn("{} unchanged: slot {:X} of the collision proxy holds {:X}", feature, kCreateClone, slot);
            return;
        }
        table.write_vfunc(kCreateClone, &NoClone);
        spdlog::info("{}: a copied object no longer shares the collision of the one it was copied from", feature);
    }

    void InstallHandPoses()
    {
        constexpr std::string_view feature = "hand poses";
        const auto og = VerifiedRuntime(feature);
        if (!og)
            return;
        const auto& pose = *og ? kHandPoseOg : kHandPoseNg;
        const auto site = Address(fusionframework::ids::CrashGuards::HandIkControlsModify) + pose.test;
        if (!VerifySite(feature, site, pose.bytes))
            return;
        if (!REL::WriteSafeData(site + kHandPoseCondition, kUnsignedSkip)) {
            spdlog::error("{} not installed: could not write the test", feature);
            return;
        }
        spdlog::info("{}: a hand with a negative bone number is left out", feature);
    }

    void InstallSeatOfNoOne()
    {
        if (fusionframework::hooks::Install({ fusionframework::ids::CrashGuards::GetCurrentFurniture, reinterpret_cast<void*>(&SeatOrNone),
                                                reinterpret_cast<void**>(&g_getCurrentFurniture) },
                "seat of a disabled actor"))
            spdlog::info("seat of a disabled actor: a scene that asks for it no longer crashes the game");
    }

    void InstallUnloadedWhileAnimating()
    {
        constexpr std::string_view feature = "actor unloaded while its animations load";
        const fusionframework::hooks::Hook hooks[]{
            { fusionframework::ids::CrashGuards::AddActorWeaponsToTargetKeywords, reinterpret_cast<void*>(&AddWeaponKeywords),
                reinterpret_cast<void**>(&g_addWeaponKeywords) },
            { fusionframework::ids::CrashGuards::SetAnimationGraphManager, reinterpret_cast<void*>(&SetGraphManager),
                reinterpret_cast<void**>(&g_setGraphManager) },
        };
        if (fusionframework::hooks::Install(hooks, feature))
            spdlog::info("{}: no longer crashes the game", feature);
    }

    void InstallArchiveFolders()
    {
        constexpr std::string_view feature = "archive folders";
        const auto og = VerifiedRuntime(feature);
        if (!og)
            return;
        const auto& listing = *og ? kFolderListingOg : kFolderListingNg;
        const auto function = Address(fusionframework::ids::CrashGuards::TraversePath);
        if (!VerifySite(feature, function + listing.dot, listing.dotBytes) ||
            !VerifySite(feature, function + listing.dotDot, listing.dotDotBytes) ||
            !VerifySite(feature, function + listing.next, listing.nextBytes))
            return;
        if (!REL::WriteSafeData(function + listing.dot + kDotDistance, DotDistance(listing)) ||
            !REL::WriteSafeData(function + listing.dotDot + kDotDotDistance, DotDotDistance(listing))) {
            spdlog::error("{} not installed: could not write the jumps", feature);
            return;
        }
        spdlog::info("{}: a folder with the archive attribute is no longer listed as a file", feature);
    }
}
