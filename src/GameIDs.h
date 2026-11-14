#pragma once
// Address Library ids CommonLibF4 does not name (OG 1.10.163, AE 1.11.x).
#include <REL/Relocation.h>

namespace fusionframework::ids {
namespace LeftHand {
    // BipedAnim::RemoveBipedWeapon(BIPED_OBJECT, bool queue3DTasks). OG exact_match (fan PDB); AE ida_names70: the callee
    // of AE Actor::RemoveWeapon at OG's spot, with OG's buffered-object loop and RemovePart. Moved from Northern Fables
    // (in game there).
    inline constexpr REL::VariantID RemoveBipedWeapon{ 919473, 2194354 };
}
namespace Explosion {
    inline constexpr REL::VariantID SpawnExplosion{ 1013178, 2236642 };
}
namespace CharacterCreation {
    // Moved from Tales (in-game proven there): the chargen utility pair (object, busy flag), its sex switch and
    // LooksMenu's bone-region rebuild.
    inline constexpr REL::VariantID ChargenUtils{ 933771, 4803944 };
    inline constexpr REL::VariantID ChangeSex{ 723837, 2227266 };
    inline constexpr REL::VariantID InitializeBoneRegions{ 513878, 2223356 };
}
namespace Damage {
    // void ActorUtils::CalculateDamageTypeResistances(Actor*): rebuilds the typed resistances from the
    // race/class/base property sheets and worn armor on equip, unequip, drop and FinishLoadGame.
    inline constexpr REL::VariantID CalculateDamageTypeResistances{ 886654, 2227187 };
    // float HitData::DetermineCriticalDamage(): all three callers (melee, projectile and weapon-explosion
    // InitializeHitData) read healthDamage right after it. AE matched by body and callers on 1.11.221/240.
    inline constexpr REL::VariantID DetermineCriticalDamage{ 470088, 2236866 };
    // HitData::CollectDamage's per-damage-type lambda: (capture*, TESForm* type, uint32 value), capture =
    // {NiPointer<Actor>* target, float* damageMult, HitData*, NiPointer<Actor>* aggressor}.
    inline constexpr REL::VariantID CollectDamageType{ 308245, 2236870 };
}
namespace PrecombineIndex {
    // BGSCombinedCellGeometryDB::CDX and its BPTree, moved from Tales. OG: 1.10.155 PDB bridged to 1.10.163 by
    // .pdata index; AE matched by callers, callees and layout on 1.11.240. Each OG id resolves only in 1.10.163,
    // each AE id in 1.11.137-240. Evidence: docs/re/CDX_SHADOW_INDEX.md.
    inline constexpr REL::VariantID Register{ 1255135, 2199424 };      // CDX::Register(name, index)
    inline constexpr REL::VariantID BatchRequest{ 321633, 2199283 };   // CDX::BatchRequest
    inline constexpr REL::VariantID PreloadGrid{ 733297, 2199284 };    // CDX::PreloadGrid
    inline constexpr REL::VariantID CursorGoto{ 939871, 2199354 };     // BPTree::CursorGoto
}
// Fusion Fixes (src/fixes); each is byte-verified before patching.
namespace CombatPathingAE {
    // Next-gen only (absent from the OG database); docs/fixes/combat-attack-location.md.
    inline constexpr REL::ID FindAttackLocationFlood{ 2240643 };
}
namespace InteriorCell {
    // TESObjectCELL::CalcRefCenterPoint's calcMinMaxFunc lambda (1.10.155 PDB); docs/fixes/interior-coordinate-limit.md.
    inline constexpr REL::VariantID CalcRefCenterMinMax{ 1486690, 2200549 };
}
namespace Conditions {
    // TESCondition::IsTrue(ConditionCheckParams&); docs/fixes/STORY_CONDITION_SCOPE.md.
    inline constexpr REL::VariantID IsTrueScoped{ 743921, 2211990 };
}
// Moved from F4FS [EngineFixes] (FusionFramework.toml [Fixes]); redb al/decomp + original bytes on 1.10.163 /
// 1.11.221 / 1.11.240, each byte-gated before patching (docs/fixes/streamer-stability.md and the papyrus/scaleform docs).
namespace StreamerSlots {
    inline constexpr REL::VariantID FindSlot{ 351502, 2268830 };
    inline constexpr REL::VariantID RunControl{ 166931, 2268844 };
    // Original RunControl lookup: redb/capstone 163 / 221 / 240; AE has an inlined FindSlot.
    inline constexpr std::ptrdiff_t kLookupOgOffset = 0x148;
    inline constexpr std::ptrdiff_t kLookupAeOffset = 0x4F6;
}
namespace StreamerColdList {
    // OG GetEntry is inlined into AE RunControl; redb al and original bodies.
    inline constexpr REL::ID GetEntryOg{ 1308512 };
    // Original GetEntry (OG) / inlined RunControl (AE), byte-identical AE offsets on 221 / 240.
    inline constexpr std::ptrdiff_t kScanOgOffset = 0x251;
    inline constexpr std::ptrdiff_t kScanAeOffset = 0xB93;
    inline constexpr std::ptrdiff_t kHeadOgOffset = 0x26C;
    inline constexpr std::ptrdiff_t kHeadAeOffset = 0xBB1;
}
namespace StreamerAtomicSignal {
    // redb: RunPhysicalRead, verified by body (AE thread-entry names are misleading).
    inline constexpr REL::VariantID RunPhysicalRead{ 854720, 2268845 };
    // Original RunPhysicalRead completion counter, capstone over all three supported executables.
    inline constexpr std::ptrdiff_t kSignalOgOffset = 0x1F1;
    inline constexpr std::ptrdiff_t kSignalAeOffset = 0x1E8;
}
namespace BSFilePrefetch {
    // AE inlines Close in both destructors.
    inline constexpr REL::VariantID Close{ 940676, 2268937 };
    inline constexpr REL::VariantID Destroy{ 1313661, 2268934 };
    inline constexpr REL::VariantID ScalarDestroy{ 772883, 2268962 };
    inline constexpr REL::VariantID CacheDestroy{ 719458, 2268928 };
    inline constexpr REL::VariantID Prefetch{ 710441, 2268954 };
    // AE shared refcount-release helper contains an inlined PageCache destructor; OG calls CacheDestroy.
    inline constexpr REL::ID CacheReleaseAe{ 2268966 };
    // AE CacheReleaseAe past its null test + je rel32 (capstone 221/240): `push rbx; sub rsp, 0x20`, 5 movable bytes.
    inline constexpr std::ptrdiff_t kCacheReleaseBodyAeOffset = 9;
}
namespace ScaleformFastStrings {
    // ASConstString / AS3 String.
    inline constexpr REL::VariantID GetLength{ 1121735, 2290022 };
    inline constexpr REL::VariantID GetCharAt{ 1481440, 2290020 };
    inline constexpr REL::VariantID SubstringNode{ 441318, 2290032 };
    inline constexpr REL::VariantID AS3IndexOf{ 415224, 2288587 };
    // Exact callees of SubstringNode and AS3indexOf, verified with redb xrefs/decomp (not the other CreateStringNode overloads).
    inline constexpr REL::VariantID CreateStringNode{ 1335615, 2290017 };
    inline constexpr REL::VariantID SetInteger{ 577919, 2286610 };
}
namespace ScaleformFirstInit {
    // redb: Main::Swap (163 0xD38700, 221 0xC32EC0, 240 0xC33250). Its first statement calls
    // BSScaleformRenderer::Initialize while the renderer is uninitialised: `call rel32` at +0x24 on all three (redb xrefs).
    inline constexpr REL::VariantID MainSwap{ 1075087, 2228913 };
    inline constexpr std::ptrdiff_t kInitializeCallOffset = 0x24;
}
// [Archives] (src/archives), moved from F4FS: redb (1.10.155 PDB names bridged to 163; AE ids from AL, checked on
// 1.11.221 and 1.11.240). NG 1.10.98x shares the AE ids; its bytes were not checked, the installer's byte gates cover it.
namespace Archives {
    // BSResource::Archive2::Register: OG 163 0x1b6f6c0, AE 240 0x169c0b0.
    inline constexpr REL::VariantID Register{ 1566228, 2269272 };
    // Register (OG 163): `cmp dword [rsp+74h], 1; ja` rejects BTDX version > 1 (163 0x1b6fa9b). AE checks `<= 8`
    // through its DataLoader and needs no patch.
    inline constexpr std::ptrdiff_t kRegisterVersionGateOg = 0x3DB;
    // BSTEventSource<Archive2::RegisteredEvent>::Notify, called only by Register: OG 0x1b79d80, AE 240 0x16a3960.
    inline constexpr REL::VariantID Notify{ 1285198, 2269412 };
    // Archive2::DataReader::DataLoader::GetData(loader, const BSTSmartPointer<Stream>&, void*, size): OG 0x1b78970, AE 240 0x16a2a60.
    inline constexpr REL::VariantID DataLoaderGetData{ 1266849, 2269402 };
    // BSTextureStreamer::ReadMipsToTexture(Stream&, void*): OG 0x1caf140, AE 240 0x17c6c20.
    inline constexpr REL::VariantID ReadMipsToTexture{ 916914, 2275483 };
    // Archive2::BSALoader::BSALoader(const BSTSmartPointer<Stream>&, bool stringsOnly), called by RegisterBSA (the
    // "BSA\0" branch of Register) and IterateArchivePathStrings: OG 0x1b740c0, AE 221 0x169fa30, AE 240 0x169fd90.
    inline constexpr REL::VariantID BsaLoaderCtor{ 485331, 2269339 };
    // MemoryManager::AutoScrapBuffer::AutoScrapBuffer(size, alignment): OG 0x1b0ecc0, AE 240 0x1657af0. The default
    // constructor is CommonLibF4's RE::MemoryManager::AutoScrapBuffer.
    inline constexpr REL::VariantID AutoScrapBufferSized{ 1305199, 2267866 };
    // Archive2::ReaderStream::spSource (redb ctor/DoOpen/DoClone: OG 163 size 0x40, AE 240 size 0x48; the fields after
    // it keep their order). Flags: "standard" (zlib) context, platform context, embedded name (BSA).
    inline constexpr std::size_t kReaderSourceOg = 0x10;
    inline constexpr std::size_t kReaderSourceNgAe = 0x18;
    inline constexpr std::uint32_t kReaderStandardFlagOg = 0x100;
    inline constexpr std::uint32_t kReaderStandardFlagNgAe = 0x400;
    inline constexpr std::uint32_t kReaderPlatformFlagOg = 0x200;
    inline constexpr std::uint32_t kReaderPlatformFlagNgAe = 0x800;
    inline constexpr std::uint32_t kReaderEmbeddedNameFlagOg = 0x2000;
    inline constexpr std::uint32_t kReaderEmbeddedNameFlagNgAe = 0x8000;
}
namespace PipboyModel {
    // Moved from Tales. PlayerCharacter::SetAnimationGraphManagerImpl (OG 1459087, AE 2233263) releases and requests
    // the role-4 Pip-Boy subgraph into player+0x8C8 with these two calls; same arguments on 1.10.155 and 1.11.240.
    inline constexpr REL::VariantID RequestAnimationSubGraph{ 185117, 2236382 };  // (Actor, Manager, Role, keywords, priority, handles, ids)
    inline constexpr REL::VariantID ReleaseSubGraph{ 143557, 2236386 };           // (Actor, handles, bool)
    // QSource<TESEquipEvent>, between EnterSneaking and EscortWaitStart in both id-spaces.
    inline constexpr REL::VariantID EquipEventSource{ 1251703, 2201838 };
}
// Battle swap (src/music); evidence in docs/re/battle-music.md.
namespace BattleMusic {
    // void BSMusicEvent::ProcessEvent(const BSMusicEvent*): every music add/remove/pause goes through it, CombatManager's
    // battle music included (UpdateCombatMusic, its AE copy inlined in UpdateMainThread, LoadGame, Revert). OG 1.10.163
    // 0x2486D40, AE 1.11.240 0x1DEECD0; both are `mov rdx, rcx; lea rcx, [MESource]; jmp Notify`.
    inline constexpr REL::VariantID ProcessMusicEvent{ 1077896, 2300610 };
    // BGSMusicType* BGSAudio::QBattleMusic(): the battle music default object (BTMS, slot 8). OG 1.10.163 0x82FD60 (PDB
    // name), AE 1.11.240 0x828FA0 (`DefaultObject(8)`, the call in AE UpdateCombatMusic).
    inline constexpr REL::VariantID QBattleMusic{ 172779, 2214787 };
}
// Moved from B21_TES (src/tes).
namespace Magic {
    inline constexpr REL::VariantID GetAssociatedResource{ 153312, 2226466 };
    inline constexpr REL::VariantID UsesResourceWhileCharging{ 1548990, 2226468 };
    inline constexpr REL::VariantID UsesResourceWhileCasting{ 45965, 2226469 };
    inline constexpr REL::VariantID UsesResourceOnRelease{ 1269169, 2226470 };
    inline constexpr REL::VariantID MagicItemGetCost{ 1499699, 2189851 };
    inline constexpr REL::VariantID EffectItemGetCost{ 1575288, 2189610 };
    inline constexpr REL::VariantID AdjustMagicSpellCost{ 899491, 2209092 };
}
namespace Player {
    inline constexpr REL::VariantID SetLevel{ 1165377, 2232966 };
}
// Moved from B21_AnimationBridge (src/animation, reached there as bridge::ids).
namespace AnimationBridge {
    inline constexpr REL::ID SystemTimeClock{ 689807, 2234046, 2234046 };
    // HitFrameHandler::executeHandler(Actor&, const BSFixedString& payload): the engine's "HitFrame" graph-event
    // handler. OG 0xF6B920 (exact_match 85), AE 0xDFCD90 (bsim 65, decompiles to the same body). It ignores
    // `this`; an empty payload means the actor's current melee equip index. It queues Actor::MeleeAttack.
    inline constexpr REL::ID HitFrame{ 88020, 2235282, 2235282 };
    // static TESObjectWEAP::Fire(const BGSObjectInstanceT<TESObjectWEAP>&, TESObjectREFR*, BGSEquipIndex, TESAmmo*,
    // AlchemyItem*): addrlib 90 on both. WeaponFireHandler::executeHandler passes the equip index as a plain uint32.
    inline constexpr REL::ID WeaponFire{ 1056037, 2198960, 2198960 };
    // void EquippedWeaponData::StopLoopingFireSounds(EquippedWeaponData*): stops hAttackSound/hReverbSound when looping.
    // OG 0xE6F5D0 (exact_match 85, AL 815659), AE 0xD30A80 (bsim 65, AL 2232277, same body). Actor::SetAttackState calls it
    // when the state leaves 16; a graphless gun creature never leaves it, so its loop played on after the burst and death.
    inline constexpr REL::ID StopLoopingFireSounds{ 815659, 2232277, 2232277 };

    // bool ActorMediator::DoAction(ActorMediator*, BGSActionData*): OG exact_match 85; AE 0xCE97A0 exact_match 70, the jump
    // target of TESActionData::DoIt (AE exact_match 75), decompiles to OG's body with GetEvent/RunEvent inlined.
    inline constexpr REL::VariantID DoAction{ 502376, 2231428 };
    // bool ActorMediator::DoActionGetEvent(ActorMediator*, BGSActionData*): OG exact_match 85; AE 0xCE99E0 bsim 65, body
    // identical to OG (TestAction 0xCEBC80, InterpretAction 0xC56860, TestInterpretedAction 0xCEC550, InspectAction).
    inline constexpr REL::VariantID DoActionGetEvent{ 661649, 2231431 };
    // static void ActorStateManager::SetStatesBeforeAction(BGSActionData&): OG exact_match 85; AE 0xCEC720, called by AE DoAction.
    inline constexpr REL::VariantID SetStatesBeforeAction{ 121956, 2231477 };
    // static void ActorStateManager::SetStatesAfterAction(BGSActionData&, bool started): OG exact_match 85; AE 0xCEC9B0, called by
    // AE DoAction with the graph result.
    inline constexpr REL::VariantID SetStatesAfterAction{ 267243, 2231478 };
    // static bool bhkWorld::SetMotion(NiAVObject*, hknpMotionPropertiesId::Preset {1 dynamic, 2 keyframed}, bool recurse,
    // bool force, bool allowActivate): addrlib 90 on both; Actor::KillImpl's graphless death path calls it (DYNAMIC, 1, 1, 1).
    inline constexpr REL::VariantID SetMotion{ 357289, 2277723 };
    // void AIProcess::DoKnockExplosion(AIProcess*, Actor*, const NiPoint3* source, float magnitude): OG 0xE83A60 exact_match 85;
    // AE 0xD46AB0 (AL 2232584, the AE caller of CanKnockDown with the same body: knockState 2, SetMotion, AddExplosionImpulse).
    // Without a graph ragdoll it only gives the char controller a velocity modifier and never ragdolls.
    inline constexpr REL::VariantID DoKnockExplosion{ 803087, 2232584 };
    // bool Actor::CanKnockDown(Actor*, bool): OG 0xD89DD0, AE 0xC73EC0, exact_match 85 on both.
    inline constexpr REL::VariantID CanKnockDown{ 1408026, 2229906 };
    // void TESHavokUtilities::AddExplosionImpulse(NiAVObject*, const hkVector4f* sourceHavok, float magnitude, void*): OG 0x63BF40
    // exact_match 85; AE 0x6AD760 is the call in AE DoKnockExplosion with the same arguments.
    inline constexpr REL::VariantID AddExplosionImpulse{ 1092820, 2208701 };
    // void hknpBSWorld::markForWrite() / unmarkForWrite(): OG 0x1D6D890 / 0x1D6D8B0 (manual 95); AE 0x1873020 / 0x1873040, the
    // calls around SetMotion in AE KillDying and DoKnockExplosion. The engine brackets every SetMotion and impulse with them,
    // on the cell's bhkWorld::m_worldNP, unless the thread's TLS byte +5433 (inside a physics step) is set.
    inline constexpr REL::VariantID MarkForWrite{ 1017544, 2277691 };
    inline constexpr REL::VariantID UnmarkForWrite{ 312883, 2277692 };
    // static bool TESHavokUtilities::NotifyReferenceOfDynamicMovement(TESObjectREFR&, bool): OG 0x63BBE0 exact_match 85; AE
    // 0x6AD3E0, the call in AE KillDying. KillImpl's graphless death path calls it (true) before SetMotion(DYNAMIC).
    inline constexpr REL::VariantID NotifyDynamicMovement{ 1134010, 2208695 };
    // Actor's IAnimationGraphManagerHolder vtable (RE::VTABLE::Actor[5]): OG 0x2D3FDB8, AE 0x2568DB0, same id in both spaces.
    // Slots 16-21 are the GetGraphVariableImpl overloads (id/float, id/bool, id/int, name/float, name/int, name/bool),
    // verified against the 1.10.155 PDB bodies and the redb vtable dumps of 1.10.163 and 1.11.240.
    inline constexpr REL::ID ActorGraphHolderVtable{ 453840, 453840, 453840 };

    // void Actor::UpdateMovement_Primary(Actor*, float): OG 0xD7CEB0 (fan_pdb/T1 match of the 1.10.155 PDB body), AE 0xC66910 (the
    // call in AE Actor::UpdateMovement 2229753, same body). It runs MovementControllerNPC::UpdateSmallDelta (vtable slot 7: the
    // path follower's speed and heading) only when GetAnimationGraphManagerImpl returns a graph, so a graphless actor gets no
    // movement and no turn even while its planner has a path.
    inline constexpr REL::VariantID UpdateMovementPrimary{ 1479787, 2229759 };
    // void AIProcess::SetDesiredSpeed(AIProcess*, float): addrlib 90 on both (AE 0xD35520, called in AE UpdateMovement_Primary).
    inline constexpr REL::VariantID SetDesiredSpeed{ 163114, 2232365 };
    // static void MovementUtils::ComputeDirectionFromEulerAngles(const NiPoint3*, NiPoint3*): addrlib 90 on both (AE 0x1E41DD0,
    // called in AE UpdateMovement_Primary).
    inline constexpr REL::VariantID ComputeDirection{ 1336929, 2301599 };
    // AIProcess setters UpdateMovement_Primary's graph branch calls for a flying actor (fly state 1-4): SetDirection(rot.z),
    // SetPitch(rot.x), SetPitchRotationSpeed(speed.x), SetRoll(rot.y), SetRollRotationSpeed(speed.y), SetHeadingRotationSpeed
    // (speed.z), each void(AIProcess*, float). OG: exact_match 85 at 0xE73A30/A70/B30/AB0/B70/AF0. AE: redb callgraph matches at
    // 0xD355C0/600/6C0/640/700/680; each AE body stores to the same middle-high offset as its OG twin (+0xC0/B8/C4/BC/C8/CC).
    inline constexpr REL::VariantID SetDirection{ 1385763, 2232369 };
    inline constexpr REL::VariantID SetPitch{ 1558929, 2232370 };
    inline constexpr REL::VariantID SetPitchRotationSpeed{ 494583, 2232376 };
    inline constexpr REL::VariantID SetRoll{ 149300, 2232372 };
    inline constexpr REL::VariantID SetRollRotationSpeed{ 667688, 2232378 };
    inline constexpr REL::VariantID SetHeadingRotationSpeed{ 321930, 2232374 };

    // void CombatBehaviorContextMelee::CalculateAnimationData(CombatBehaviorContextMelee*): OG 1.10.163 0x11665F0 (exact_match 85
    // of the 1.10.155 PDB body); AE 1.11.240 0xF7D1B0 (AL 2243572, body identical: context +0x38/+0x3C min/max distance, +0x48
    // equipment set, 0x30-byte CombatAttackData, calls 0xCD17D0 = GetAttackArray). Callers on both: StartAttack (+0x38/+0x39) and
    // GatherAttackData. AE prologue checked on the installed exe (mov rax, rsp; mov [rax+8], rcx; push rbp; push rdi).
    inline constexpr REL::VariantID CalculateAnimationData{ 891003, 2243572 };
    // bool Actor::GetAttackArray(const Actor*, BSScrapArray<InteractionUtils::InteractionCombatData>&): OG 1.10.163 0xE00340
    // (exact_match 85); AE 1.11.240 0xCD17D0 (AL 2231105, bsim 65, the call in AE CalculateAnimationData; prologue push rbx/rsi/rdi).
    inline constexpr REL::VariantID GetAttackArray{ 849116, 2231105 };
    // bool TESIdleManager::HasAction(TESIdleManager*, const TESObjectREFR*, const BGSAction*): OG 1.10.163 0x5AB380 (exact_match 85
    // of the 1.10.155 PDB body); AE 1.11.240 0x64C1F0 (AL 2207277, bsim 61; decompiles to the same body: GetIdleAnimRoot, then the
    // root overrides, NiFormArray lookup at BGSAction+0x28). Callers: CombatAnimation::CanExecute (both overloads) and
    // Actor::CanUseGunState. Prologues checked on the unpacked exes (mov [rsp+18h]/[rsp+10h], rbx; ...; sub rsp, 50h).
    inline constexpr REL::VariantID HasAction{ 574403, 2207277 };
    // bool Actor::CanRangedAttack(const Actor*, BGSEquipIndex): OG 1.10.163 0xE00F60 (AL 525124, PDB name, 64 bytes); AE 1.11.240
    // 0xCD24F0 (AL 2231131, same body: boolFlags +0x43C bit 0x100000, GetAttackState(index) in {0, 13, 17}, IsAttackReady).
    // Callers on both: CombatBehaviorGunFire/GunBurstFire/GunFireCharge/BowAttack::Enter, BGSProcedureUseWeapon::ProcessHigh.
    inline constexpr REL::VariantID CanRangedAttack{ 525124, 2231131 };
    // bool Actor::GetFireLocationOffset(Actor*, BGSEquipIndex, const ActorStance&, const NiPoint2& aimAngles, NiPoint3& offset):
    // OG 1.10.163 0xE045E0 (AL 210509, PDB name), AE 1.11.240 0xCD61F0 (AL 2231168, same body: EquippedWeaponData::
    // GetFireLocationData(stance key), false + zero offset without it). Callers on both: AIProcess::UpdateGunState,
    // Actor::GetCurrentFireLocation, CombatProjectileAimController::CalculateFireLocationOffset.
    inline constexpr REL::VariantID GetFireLocationOffset{ 210509, 2231168 };
}
}
