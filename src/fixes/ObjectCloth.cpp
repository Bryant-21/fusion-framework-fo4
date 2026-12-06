#include "fusionframework/Game.h"

#include "ObjectCloth.h"
#include "ObjectClothRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <array>
#include <cstddef>
#include <vector>

namespace fusionfixes::objectcloth {
    namespace {
        template <class T>
        struct HkArray {
            T* data;
            std::int32_t size;
            std::int32_t capacityAndFlags;
        };

        // hkStringPtr keeps an ownership flag in bit 0.
        const char* HkString(std::uintptr_t a_ptr)
        {
            return reinterpret_cast<const char*>(a_ptr & ~std::uintptr_t{ 1 });
        }

        // Havok cloth layouts from the 1.10.155 PDB; the retail runtimes share them.
        struct HkTransformSetDefinition {
            void* vtable;
            std::uint64_t refCount;
            std::uintptr_t name;
            std::int32_t type;
            std::uint32_t numTransforms;
        };
        static_assert(offsetof(HkTransformSetDefinition, numTransforms) == 0x1C);

        struct HkClothData {
            void* vtable;
            std::uint64_t refCount;
            std::uintptr_t name;
            HkArray<const void*> simClothDatas;
            HkArray<const void*> bufferDefinitions;
            HkArray<const HkTransformSetDefinition*> transformSetDefinitions;
        };
        static_assert(offsetof(HkClothData, transformSetDefinitions) == 0x38);

        struct HkSkeleton {
            void* vtable;
            std::uint64_t refCount;
            std::uintptr_t name;
            HkArray<const std::int16_t> parentIndices;
            HkArray<const std::byte> bones;
        };
        static_assert(offsetof(HkSkeleton, bones) == 0x28);

        // BSClothExtraData: CreateInstance reads instances at +0x70 and cloth data at +0x18/+0x28 on 1.10.163 and 1.11.240.
        struct ClothExtraData : RE::NiExtraData {
            RE::BSTArray<const HkClothData*> clothData;
            RE::BSTSet<const HkSkeleton*> skeletons;
            RE::BSTArray<void*> instances;
            void* world;
        };
        static_assert(offsetof(ClothExtraData, clothData) == 0x18);
        static_assert(offsetof(ClothExtraData, skeletons) == 0x30);
        static_assert(offsetof(ClothExtraData, instances) == 0x60);
        static_assert(sizeof(ClothExtraData) == 0x80);

        using CreateClothFn = ClothExtraData* (*)(RE::NiAVObject&, const char*, const RE::NiTransform&, RE::NiAVObject*);
        CreateClothFn g_createCloth = nullptr;
        using AttachBipedWeaponFn = void (*)(RE::BipedAnim*, const void*, std::uint32_t);
        void* g_attachBipedWeapon = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_ObjectCloth" };

        ClothExtraData* Cloth(RE::NiAVObject& a_3d)
        {
            static const RE::BSFixedString key{ "CED" };  // BSClothExtraData::ExtraDataStr
            return static_cast<ClothExtraData*>(a_3d.GetExtraData(key));
        }

        // Every transform set must find its skeleton, or the engine instantiates a null one and crashes.
        bool Instantiable(const ClothExtraData& a_cloth)
        {
            std::vector<Skeleton> skeletons;
            for (const auto* skeleton : a_cloth.skeletons) {
                if (!skeleton)
                    return false;
                skeletons.push_back({ HkString(skeleton->name), skeleton->bones.size });
            }
            for (const auto* data : a_cloth.clothData) {
                if (!data)
                    return false;
                const auto& sets = data->transformSetDefinitions;
                for (std::int32_t i = 0; i < sets.size; ++i) {
                    if (!sets.data[i] || !TransformSetResolves({ HkString(sets.data[i]->name), sets.data[i]->numTransforms }, skeletons))
                        return false;
                }
            }
            return true;
        }

        ClothExtraData* CreateCloth(RE::NiAVObject& a_3d, const ClothExtraData& a_cloth, const char* a_model, const RE::NiTransform& a_transform)
        {
            if (!Instantiable(a_cloth)) {
                spdlog::warn("object cloth: {} keeps no cloth, a transform set has no matching skeleton", a_model ? a_model : "?");
                return nullptr;
            }
            return g_createCloth(a_3d, a_model, a_transform, &a_3d);
        }

        // TESObjectREFR::InitHavok passes no skeleton root, so BSInstantiationUtil builds no transform set and
        // hclClothInstance::setTransformSet reads a null one as the cell loads. The cloth's bones are the ref's own nodes.
        ClothExtraData* CreatePlacedCloth(RE::NiAVObject& a_3d, const char* a_model, const RE::NiTransform& a_transform, RE::NiAVObject* a_root)
        {
            const auto* cloth = a_root ? nullptr : Cloth(a_3d);
            return cloth ? CreateCloth(a_3d, *cloth, a_model, a_transform) : g_createCloth(a_3d, a_model, a_transform, a_root);
        }

        // AttachBipedWeapon loads the weapon but never instantiates its cloth (only AttachSkinnedObject and InitHavok do).
        // As AttachSkinnedObject does, the cloth joins the actor's cell cloth world; RunBiped3DDetach, Actor::DetachHavok
        // and Actor::MoveHavok walk the actor's 3D, so they take it out and move it like worn cloth.
        void AttachBipedWeaponWithCloth(RE::BipedAnim* a_biped, const void* a_weapon, std::uint32_t a_equipIndex)
        {
            reinterpret_cast<AttachBipedWeaponFn>(g_attachBipedWeapon)(a_biped, a_weapon, a_equipIndex);
            const auto actor = a_biped->actorRef.get();
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (!world || !world->m_clothWorld)
                return;
            static REL::Relocation<void (*)(ClothExtraData*, void*)> setWorld{ fusionframework::ids::ObjectCloth::SetWorld };
            for (auto slot = std::to_underlying(RE::BIPED_OBJECT::kEditorTotal); slot < std::to_underlying(RE::BIPED_OBJECT::kTotal); ++slot) {
                auto& object = a_biped->object[slot];
                auto* clone = object.partClone.get();
                const auto* cloth = clone ? Cloth(*clone) : nullptr;
                if (!cloth || !cloth->instances.empty())
                    continue;
                if (auto* created = CreateCloth(*clone, *cloth, object.part ? object.part->GetModel() : nullptr, clone->world))
                    setWorld(created, world->m_clothWorld.get());
            }
        }

        bool StartAttachedCloth(RE::NiAVObject& a_3d, RE::NiNode* a_skeleton, void* a_world)
        {
            bool started = false;
            const auto* cloth = Cloth(a_3d);
            if (cloth && cloth->instances.empty() && Instantiable(*cloth)) {
                if (auto* created = g_createCloth(a_3d, "", a_skeleton->world, a_skeleton)) {
                    static REL::Relocation<void (*)(ClothExtraData*, void*)> setWorld{ fusionframework::ids::ObjectCloth::SetWorld };
                    setWorld(created, a_world);
                    started = true;
                }
            }
            if (auto* node = a_3d.IsNode()) {
                for (auto& child : node->children) {
                    if (child)
                        started |= StartAttachedCloth(*child, a_skeleton, a_world);
                }
            }
            return started;
        }

        // Object-mod models attach through connect points after LoadBipedParts has started the part's cloth, and that path
        // never creates any, so cloth on an object-mod part hangs rigid. Like AttachSkinnedObject, cloth found under the attach node
        // binds to the biped's skeleton and joins the cell's cloth world, then the actor's cloth cache refreshes.
        using AttachModsFn = const void* (*)(std::uint32_t, RE::Actor&, RE::NiNode*, const void*, bool, const void*, void*);
        void* g_attachMods = nullptr;

        const void* AttachModsWithCloth(std::uint32_t a_part, RE::Actor& a_actor, RE::NiNode* a_attachNode, const void* a_args,
            bool a_firstPerson, const void* a_instance, void* a_handles)
        {
            const auto* result = reinterpret_cast<AttachModsFn>(g_attachMods)(a_part, a_actor, a_attachNode, a_args, a_firstPerson, a_instance, a_handles);
            auto* player = a_firstPerson ? RE::PlayerCharacter::GetSingleton() : nullptr;
            const auto& biped = player && std::addressof(a_actor) == player ? player->firstPersonBipedAnim : a_actor.biped;
            auto* skeleton = biped ? biped->root : nullptr;
            auto* cell = a_actor.GetParentCell();
            auto* world = cell ? cell->GetbhkWorld() : nullptr;
            if (a_attachNode && skeleton && world && world->m_clothWorld && StartAttachedCloth(*a_attachNode, skeleton, world->m_clothWorld.get()) &&
                a_actor.currentProcess) {
                static REL::Relocation<void (*)(RE::AIProcess*, const RE::Actor&)> refresh{ fusionframework::ids::ObjectCloth::RefreshClothExtraDataCache };
                refresh(a_actor.currentProcess, a_actor);
            }
            return result;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("object cloth");
        if (!og)
            return;
        using namespace fusionframework::ids::ObjectCloth;
        const auto site = REL::Relocation<std::uintptr_t>{ InitHavok }.address() + (*og ? kCreateClothCallOg : kCreateClothCallAe);
        const auto target = REL::Relocation<std::uintptr_t>{ CreateClothFor3d }.address();
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
            spdlog::warn("object cloth unchanged: TESObjectREFR::InitHavok does not call CreateClothFor3d at {:X}; jump owner={}", site, JumpOwner(site));
            return;
        }
        g_trampoline.create(16);
        g_createCloth = reinterpret_cast<CreateClothFn>(g_trampoline.write_call<5>(site, &CreatePlacedCloth));
        spdlog::info("object cloth installed: placed references simulate their cloth against their own 3D");

        constexpr std::array<std::uint8_t, 7> kAttachWeaponOg{ 0x4C, 0x8B, 0xDC, 0x45, 0x89, 0x43, 0x18 };
        constexpr std::array<std::uint8_t, 7> kAttachWeaponAe{ 0x40, 0x55, 0x56, 0x41, 0x54, 0x41, 0x56 };
        const auto attach = REL::Relocation<std::uintptr_t>{ AttachBipedWeapon }.address();
        if (!VerifySite("object cloth (held weapons)", attach, *og ? kAttachWeaponOg : kAttachWeaponAe))
            return;
        const fusionframework::hooks::Hook hook{ attach, reinterpret_cast<void*>(&AttachBipedWeaponWithCloth), &g_attachBipedWeapon };
        if (fusionframework::hooks::Install(hook, "object cloth (held weapons)"))
            spdlog::info("object cloth installed: weapons actors hold simulate their cloth");

        constexpr std::array<std::uint8_t, 10> kAttachMods{ 0x48, 0x89, 0x6C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x20 };
        const auto attachMods = REL::Relocation<std::uintptr_t>{ AttachModsForBipedObject }.address();
        if (!VerifySite("object cloth (attached mods)", attachMods, kAttachMods))
            return;
        const fusionframework::hooks::Hook modsHook{ attachMods, reinterpret_cast<void*>(&AttachModsWithCloth), &g_attachMods };
        if (fusionframework::hooks::Install(modsHook, "object cloth (attached mods)"))
            spdlog::info("object cloth installed: object-mod models worn at connect points simulate their cloth");
    }
}
