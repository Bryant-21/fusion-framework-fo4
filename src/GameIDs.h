#pragma once
// Address Library ids CommonLibF4 does not name (OG 1.10.163, AE 1.11.x).
#include <REL/Relocation.h>

namespace fusionframework::ids {
namespace TerrainEdits {
    // MoveActor samples LAND before rescuing actors below it: its only LandHeight call.
    inline constexpr REL::VariantID BuildMinMaxTree{ 156037, 2256001 };
    inline constexpr REL::VariantID MoveActor{ 737625, 2229934 };
    inline constexpr REL::VariantID LandHeight{ 58595, 2192072 };
    inline constexpr REL::VariantID CellWaterHeight{ 486913, 2200268 };
    inline constexpr REL::Offset GroundCheck{ 0x8A9, 0xA33 };
}
namespace Precombined {
    // hknpMaskedShape(const hknpShape*): 112 bytes. It leaves m_properties null, so impact materials need lending.
    inline constexpr REL::VariantID MaskedShapeConstruct{ 236588, 2280866 };
    // hknpWorld::setBodyShape(hknpBodyId, const hknpShape*): same body on AE 1.11.240.
    inline constexpr REL::VariantID WorldSetBodyShape{ 531033, 2255625 };
    // TESObjectCELL::IsCombinedObjectRef(const TESObjectREFR&) -> bool: the reference is drawn and collides as part of the
    // cell's precombined meshes. OG 0x3B34C0 (AL 350700), AE 0x4C9520 (AL 2200244).
    inline constexpr REL::VariantID IsCombinedObjectRef{ 350700, 2200244 };
}
namespace LeftHand {
    // BipedAnim::RemoveBipedWeapon(BIPED_OBJECT, bool queue3DTasks). OG exact_match; AE: the callee
    // of AE Actor::RemoveWeapon at OG's spot, with OG's buffered-object loop and RemovePart.
    inline constexpr REL::VariantID RemoveBipedWeapon{ 919473, 2194354 };
    // BGSMod::DetachParentsAddedByNode(NiPointer<NiAVObject>* part, NiNode* root): for each of the part's mod attach
    // points (P-Barrel...) detaches the first node of that name found under `root`. OG 0x2F3990, AE 1.11.240 0x4356F0.
    inline constexpr REL::VariantID DetachParentsAddedByNode{ 1548116, 2197536 };
    // AttackBlockHandler::HandleLeftAttackEvent(const ButtonEvent*): the aim / block button.
    inline constexpr REL::VariantID HandleLeftAttack{ 437499, 2234892 };
    // Its call in BipedAnim::RemovePart (ids::AnimationBridge::RemovePart), which passes &BIPOBJECT::partClone and the
    // biped's whole root (redb: OG 1.10.163 0x1BE2C6, AE 1.11.240 0x358DA9; AE checked on disk).
    inline constexpr std::ptrdiff_t kRemovePartDetachCallOg = 0x376;
    inline constexpr std::ptrdiff_t kRemovePartDetachCallAe = 0x2F9;
    // bool ExtraDataList::CompareListForUI(const ExtraDataList*): true when the two stacks are two rows in an item list. OG
    // 0x828D0, AE 1.11.240 0x276290. Neither list may be null.
    inline constexpr REL::VariantID CompareListForUI{ 744864, 2190100 };
}
namespace WorkshopJournal {
    // Workshop::UpdateAttachedSplines(const ContextData&, TESObjectREFR*): the wires of a moved object follow it, as
    // CancelActiveEdit calls it after putting a held object back (OG 1.10.163 0x20D930; AE 1.11.240 0x399C90, the call at
    // the same spot in AE CancelActiveEdit).
    inline constexpr REL::VariantID UpdateAttachedSplines{ 43126, 2195157 };
}
namespace Condition {
    inline constexpr REL::VariantID ActorEquipObject{ 837942, 2230478 };
    inline constexpr REL::VariantID RegisterWeaponFiredEvent{ 528622, 2198914 };
    inline constexpr REL::VariantID ActorResetInventory{ 1265261, 2229723 };
    inline constexpr REL::VariantID ActorWeaponSwingCallback{ 756189, 2231106 };
    inline constexpr REL::VariantID CalculateItemHealthArmorBonus{ 518806, 2209088 };
    inline constexpr REL::VariantID PowerArmorDamageExternalLimb{ 1031548, 2219520 };
}
namespace Components {
    // WorkbenchMenuBase::GenerateBestRecipe(costs, const BGSInventoryList&, scrap out); nsWorkbenchUtils::GiveSpareChangeToPlayer
    // (costs, scrap, destination, bool applyWorkshopMultiplier).
    inline constexpr REL::VariantID GenerateBestRecipe{ 271108, 2224941 };
    inline constexpr REL::VariantID GiveSpareChangeToPlayer{ 1266109, 2223089 };
}
namespace Explosion {
    inline constexpr REL::VariantID SpawnExplosion{ 1013178, 2236642 };
    // Explosion::CheckInit3D(this): starts sounds, then ShakeCamera(strength, pos, 0, 1). OG 0xFB0A60 (exact_match, call
    // at +0x447), AE 0xE2B7A0 (the same StartSounds-then-ShakeCamera block, call at +0x837). From fusion-papyrus and LotW.
    inline constexpr REL::VariantID CheckInit3D{ 1166533, 2236681 };
}
namespace Origins {
    // Actor::SetFactionRank(TESFaction*, int8) / RemoveFaction(TESFaction*): AE by the Papyrus natives
    // and BGSRefAlias callers (1.11.240 0xC8EE80 / 0xC8FB70, same bodies).
    inline constexpr REL::VariantID SetFactionRank{ 1545897, 2230101 };
    inline constexpr REL::VariantID RemoveFaction{ 862355, 2230115 };
    // bool Actor::AddSpell / RemoveSpell(SpellItem*): AE 1.11.240 0xCDDA50 / 0xCDDC10, same bodies and callers.
    inline constexpr REL::VariantID AddSpell{ 1433810, 2231252 };
    inline constexpr REL::VariantID RemoveSpell{ 1500183, 2231253 };
}
namespace Reputation {
    // void RegisterForTrackedStatsEvent(BSTEventSink<TESTrackedStatsEvent>*) (redb: 1.10.163 0x437910, 1.11.240 0x52e830).
    // From B21_KarmaReputation.
    inline constexpr REL::VariantID RegisterForTrackedStatsEvent{ 1110264, 2201723 };
}
namespace PerkSystem {
    // GameScript mem_Actor_HasPerk (Papyrus Actor.HasPerk native).
    inline constexpr REL::VariantID PapyrusActorHasPerk{ 581736, 2251564 };
}
namespace QuickTrade {
    // bool Actor::CalculateOffersServices(): the vendor test behind the GetOffersServicesNow condition (a current vendor
    // faction within its hours, conditions and location, with a buy/sell list or "everything not in list"). OG manual95;
    // AE callgraph45, body identical (vendor faction at +0x330) and the only caller is Script::GetOffersServiceCondition
    // Function on 1.11.221/240. OG id only in 1.10.163, AE id only in 1.11.x.
    inline constexpr REL::VariantID CalculateOffersServices{ 870693, 2230004 };
    // static void BarterMenu::OpenBarterMenu(Actor&): what Papyrus Actor.ShowBarterMenu (the dialogue Trade fragments) and
    // the ShowBarterMenu console command call; stops the actor's dialogue and queues OpenBarterMenuMessage. OG exact_match;
    // AE: Script::ShowBarterMenu's only callee on 1.11.221/240, same body. OG id only in 1.10.163, AE id only in 1.11.x.
    inline constexpr REL::VariantID OpenBarterMenu{ 1391806, 2222699 };
}
namespace TalkDistance {
    // bool PlayerCharacter::CanActivateAtADistance(TESObjectREFR*): true for any actor that can do the player a favor (a
    // companion, at any distance), else whether a perk adds an activate choice. When the crosshair's own cast hits nothing,
    // ViewCaster::UpdatePickRef takes the aim-assist actor as the pick if this answers true, with no distance test. Also
    // asked by UpdateAutoAimActor and the activation checks. OG 1.10.163 0xEBA720; AE 1.11.240 0xD78040, same body
    // (favor test, dead and state tests, entry point 14).
    inline constexpr REL::VariantID CanActivateAtADistance{ 631841, 2233225 };
}
namespace ActivateChoices {
    // void HUDQuickContainer::RefreshRolloverIconsFromMappings(): the quick-loot hints' keys, as the HUD is built and after
    // each remap. The third UIUtils::GetAllButtonsForUserEvent call (the hint of the activate choice) is "Jump"'s.
    // OG exact_match; AE: HUDQuickContainer::UpdateDisplayObject's same callee, same body.
    inline constexpr REL::VariantID RefreshQuickLootHints{ 1159721, 2221575 };
    inline constexpr REL::Offset ChoiceHintCall{ 0x126, 0xD5 };
    inline constexpr REL::VariantID GetAllButtonsForUserEvent{ 653484, 2249715, 4483347 };
}
namespace CrosshairPick {
    // ViewCaster::UpdatePickRef: its two calls to TESObjectREFR::FindReferenceFor3D(NiAVObject*) -> TESObjectREFR*. The first
    // names what the activate cast hit, the second only re-checks line of sight. OG 0x9DE450, calls to 0x408580; NG (first
    // call 0x941B7F) and AE 0x994B80, calls to 0x510490, at the same offsets.
    inline constexpr REL::VariantID UpdatePickRef{ 795749, 2219554 };
    inline constexpr REL::VariantID FindReferenceFor3D{ 766937, 2201082 };
    inline constexpr REL::Offset ActivateCall{ 0x672, 0xA9F };
    inline constexpr REL::Offset SightCall{ 0x1155, 0x1995 };
}
namespace CharacterCreation {
    // The chargen sex switch.
    inline constexpr REL::VariantID ChangeSex{ 723837, 2227266 };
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
    // TaskQueueInterface::TaskUnpackFunc(BSPackedTask&): its hit task makes the only direct call of Actor::DoHitMe(HitData&).
    // Offset checked on OG 1.10.163 and AE 1.11.221/240.
    inline constexpr REL::VariantID TaskUnpackFunc{ 1546751, 2229323 };
    inline constexpr REL::Offset DoHitMeCall{ 0x921, 0x8F7 };
    inline constexpr REL::VariantID DoHitMe{ 881215, 2231148 };
}
namespace PrecombineIndex {
    // BGSCombinedCellGeometryDB::CDX and its BPTree. AE matched by callers, callees and layout on 1.11.240. Each OG id
    // resolves only in 1.10.163, each AE id in 1.11.137-240. Evidence: docs/re/CDX_SHADOW_INDEX.md.
    inline constexpr REL::VariantID Register{ 1255135, 2199424 };      // CDX::Register(name, index)
    inline constexpr REL::VariantID BatchRequest{ 321633, 2199283 };   // CDX::BatchRequest
    inline constexpr REL::VariantID PreloadGrid{ 733297, 2199284 };    // CDX::PreloadGrid
    inline constexpr REL::VariantID CursorGoto{ 939871, 2199354 };     // BPTree::CursorGoto
}
// Fusion Fixes (src/fixes); each is byte-verified before patching.
namespace StuckLod {
    // TES::GetExteriorBufferSize (iExteriorBufferSize:General), called, never hooked: 1.10.163 0xFCF00, 1.10.984 0x2822B0,
    // 1.11.221 0x2D5E80, 1.11.240 0x2D61A0. The same 7 bytes everywhere, called by SkipVisibleDistantFadeForLoadedCells.
    inline constexpr REL::VariantID ExteriorBufferSize{ 185983, 2192113 };
}
namespace InteriorCell {
    // TESObjectCELL::CalcRefCenterPoint's calcMinMaxFunc lambda; docs/fixes/interior-coordinate-limit.md.
    inline constexpr REL::VariantID CalcRefCenterMinMax{ 1486690, 2200549 };
}
namespace DenseLand {
    // OG 0x1D0D8C0 / 0x3A2F70 / 0x191E10 / 0x192910 / 0x1CC3430. AE
    // 1.11.240: CreateIndexBuffer 0x181A7C0 (called by CreateGeometry), GetGrassParameters 0x4B9700, CreateGrass 0x33C900
    // and LoadGrassType 0x33D510 (all called by AddCellGrass, as on OG), AddInstances 0x17D6BC0 (redb match).
    inline constexpr REL::VariantID CreateIndexBuffer{ 1071944, 2276871 };
    inline constexpr REL::VariantID GetGrassParameters{ 1348019, 2200055 };
    inline constexpr REL::VariantID CreateGrass{ 583964, 2193864 };
    inline constexpr REL::VariantID LoadGrassType{ 273529, 2193866 };
    inline constexpr REL::VariantID AddInstances{ 572756, 2275764 };
}
namespace WorldStreaming {
    // TES::GetCellPriority and TESWorldSpace::PrefetchCellData, the latter called by ExteriorCellLoader::QueueCellLoad.
    inline constexpr REL::VariantID GetCellPriority{ 665767, 2192052 };
    inline constexpr REL::VariantID PrefetchCellData{ 719753, 2202848 };
    inline constexpr REL::VariantID RequestPreload{ 870294, 2199269 };
    inline constexpr REL::VariantID GetCellFromKey{ 62736, 2212733 };
    inline constexpr REL::VariantID GetVisibilityFilename{ 398742, 2200381 };
    inline constexpr REL::VariantID LoadExterior{ 1133249, 2199857 };  // LoadCellData, inlined into CellLoaderTask::Run on AE
    inline constexpr REL::VariantID LoadCell3D{ 1116612, 2200233 };
    inline constexpr REL::VariantID RequestVisibility{ 1474803, 2318165 };
    inline constexpr REL::VariantID AssignVisibility{ 337430, 2318175 };
    inline constexpr REL::VariantID CombinedPostProcess{ 93205, 2199412 };
    inline constexpr REL::VariantID UnpackerThread{ 795382, 2199447 };
    inline constexpr REL::VariantID TraverseGeometry{ 1399489, 2199295 };
    inline constexpr REL::VariantID ProcessTriShape{ 1050164, 2199414 };
    inline constexpr REL::VariantID BuildTriShapeData{ 503821, 2318210 };
    inline constexpr REL::VariantID BuildMergeInstancedTriShapeData{ 657056, 2318211 };
    inline constexpr REL::VariantID WaitBufferUntilReady{ 21070, 2276803 };
    inline constexpr REL::VariantID AddPostProcessTask{ 260486, 2275042 };
    inline constexpr REL::VariantID UpdateQueue{ 1338062, 2275041 };
    inline constexpr REL::VariantID OnIdle{ 633524, 2228917 };
    inline constexpr REL::VariantID IdleUpdateIO{ 868578, 2228918 };
    inline constexpr REL::VariantID LoadQueuedPriority{ 1310667, 2275043 };
    inline constexpr REL::VariantID PrecisionTimer{ 1300983, 2267999 };
    inline constexpr REL::VariantID PostProcessMilliseconds{ 936259, 2666545 };
    inline constexpr REL::VariantID StartTimer{ 1519469, 2320191, 4506294 };
    inline constexpr REL::VariantID RendererEnd{ 700869, 2276834 };
    inline constexpr REL::VariantID StopTimer{ 986990, 2320192, 4506295 };
    inline constexpr REL::VariantID PresentInProgress{ 530681, 2704433 };
    // Import slots: AE renumbered them, so NG keeps its own id (IAT of 1.10.984).
    inline constexpr REL::VariantID SleepImport{ 1576868, 2729565, 4823392 };
    inline constexpr REL::VariantID ResourceThread{ 678241, 2277437 };
    inline constexpr REL::VariantID AddBufferToCreate{ 604491, 2277417 };
    inline constexpr REL::VariantID AddBufferSRV{ 788160, 2277422 };
    inline constexpr REL::VariantID SetEventImport{ 1277858, 2729472 };
    inline constexpr REL::VariantID WaitForSingleObjectExImport{ 427674, 2729420, 4823404 };
    inline constexpr REL::VariantID ResourceCreatorCtor{ 1550816, 2277414 };
    inline constexpr REL::VariantID CreateEventImport{ 432912, 2729421, 4823405 };
    inline constexpr REL::VariantID CreateBuffer{ 1579954, 2277441 };
}
namespace GrassRace {
    // BGSGrassManager / TES (OG 0x18FF20 / 0x1915B0 / 0xF5D60, AE 1.11.240 0x33A690 / 0x33BFE0 /
    // 0x2CE0F0); docs/fixes/grass-shape-race.md.
    inline constexpr REL::VariantID AddCellGrass{ 171173, 2193854 };
    inline constexpr REL::VariantID RemoveCellGrass{ 334567, 2193857 };
    inline constexpr REL::VariantID HandleQueuedLoadedAreaShift{ 431181, 2192025 };
    // BSMultiStreamInstanceTriShape (OG 0x1CC34A0 / 0x6098D30 / 0x6098D48, AE 1.11.240 0x17D6C30 / 0x38DE1D0 /
    // 0x38DE1E8).
    inline constexpr REL::VariantID DoneAddingInstances{ 479269, 2275765 };
    inline constexpr REL::VariantID GroupAttachQueue{ 883450, 2704264 };
    inline constexpr REL::VariantID GroupAttachQueueLock{ 1541750, 2704267 };
}
namespace Patrol {
    // PatrolActorPackageData (AE ids by caller on 1.11.240); docs/fixes/patrol-start-at-nearest.md.
    inline constexpr REL::VariantID StartAtNearestPoint{ 720250, 2235059 };
    inline constexpr REL::VariantID SetCurrentReference{ 1172305, 2235058 };
    inline constexpr REL::VariantID GetSpace{ 57718, 2201165 };                 // TESObjectREFR::GetSpace
    inline constexpr REL::VariantID GetPatrolRefCanBeUsedBy{ 17487, 2190441 };  // ExtraDataList
}
namespace TravelArrival {
    // BGSProcedureTravelExecState::ProcessHigh / ProcessMiddleHigh (OG 0x702C70 / 0x703D40, AE 1.11.240 0x7478E0 /
    // 0x748A70).
    inline constexpr REL::VariantID ProcessHigh{ 1138895, 2211366 };
    inline constexpr REL::VariantID ProcessMiddleHigh{ 493714, 2211368 };
    // BGSAIWorldLocationRefRadius::IsRefAt (OG 0xB6F0, AE 1.11.240 0x21EE20), compared with a location's vtable slot 5.
    inline constexpr REL::VariantID RefRadiusIsRefAt{ 1016218, 2188382 };
}
namespace LegacyForceGreet {
    // TaskQueueInterface::QueueActorGreetPlayer(queue, actor, info): OG 163 0xD59B70, AE 221 0xC46710, AE 240 0xC46AA0.
    // Its only caller is BGSProcedureDialogueExecState::ProcessHigh.
    inline constexpr REL::VariantID QueueActorGreetPlayer{ 1509889, 2229206 };
    // Actor::StartGreetingPlayer(info, activated): OG 163 0xD7E0E0, AE 221 0xC67B90, AE 240 0xC67F20.
    inline constexpr REL::VariantID StartGreetingPlayer{ 993108, 2229774 };
}
namespace LegacyTerminals {
    // ViewCaster::IsActivatable(ViewCaster*, const TESObjectREFR*) -> bool: OG 163 0x9DFEC0, AE 240 0x996E30.
    inline constexpr REL::VariantID IsActivatable{ 1263461, 2219555 };
    // FirstPersonState::UpdateSittingRotation: OG 163 0x1244610, AE 240 0x1021BE0.
    inline constexpr REL::VariantID UpdateSittingRotation{ 533372, 2248271 };
}
namespace LegacyLoadDoors {
    // TESObjectDOOR::Activate: OG 163 0x33b860, AE 221 0x4690f0, AE 240 0x469410.
    inline constexpr REL::VariantID DoorActivate{ 1278339, 2198689 };
    // BGSOpenCloseForm::HandleActivate: OG 163 0x142c10, AE 221 0x304820, AE 240 0x304b40.
    inline constexpr REL::VariantID OpenCloseHandleActivate{ 767629, 2192791 };
    // Activate's only call to it, `call rel32` (redb xrefs on 163, original bytes on 221/240).
    inline constexpr std::ptrdiff_t kHandleActivateCallOffsetOg = 0x3F6;
    inline constexpr std::ptrdiff_t kHandleActivateCallOffsetAe = 0x42D;
    // TESObjectDOOR::HandleOpenFinish: OG 163 0x33d320, AE 221 0x46ad70, AE 240 0x46b090.
    inline constexpr REL::VariantID DoorHandleOpenFinish{ 775690, 2198694 };
    // Its only call to HandleActivate, the one that closes a load door again: `call rel32` at the same offset on
    // all three (redb xrefs on 163, capstone on 221/240).
    inline constexpr std::ptrdiff_t kCloseCallOffset = 0x71;
}
namespace WorldLimits {
    // LoadedAreaBound::WarpPhysicsBody(const hknpBSWorld&, hknpBodyId, hkLocalArray<hknpBodyId>&) -> bool: every warp of a
    // dynamic body or an actor that left the loaded-area bound (LoadedAreaBound::Update, WarpBodiesNotOverlappingBound
    // and the bound's trigger). OG 163 0x637EF0, AE 240 0x6AB1B0. The bound's hkAabb is at +0x10 on both.
    inline constexpr REL::VariantID WarpPhysicsBody{ 560771, 2208667 };
    inline constexpr std::ptrdiff_t kBoundAabb = 0x10;
}
namespace SaveRefusal {
    // BGSSaveLoadManager::IsSavingAllowed: OG 163 0xCEE3D0, AE 240 0xBFB3A0 (AE SaveGame's first call). The rest are its
    // callees on both (redb decomp).
    inline constexpr REL::VariantID IsSavingAllowed{ 735045, 2228045 };
    // PlayerCharacter::CheckInBorderRegion(bool* outsideAhead): OG 163 0xEB0450, AE 240 0xD6D3B0.
    inline constexpr REL::VariantID CheckInBorderRegion{ 73143, 2233055 };
    // PlayerCharacter::QIsBusyActivatingTeleportDoor: OG 163 0xEB1D80, AE 240 0xD6F140.
    inline constexpr REL::VariantID IsBusyActivatingTeleportDoor{ 1259575, 2233085 };
    // PlayerCharacter::GetUnderAIControl: OG 163 0xEAD9F0, AE 240 0xD6A3D0.
    inline constexpr REL::VariantID GetUnderAIControl{ 63719, 2233042 };
    // ExtraDataList::GetPowerArmorState: OG 163 0x99C90, AE 240 0x2909C0.
    inline constexpr REL::VariantID GetPowerArmorState{ 1297723, 2190605 };
}
namespace RaceSwitchTints {
    // BGSCharacterTint::Entries::MakeContiguous(const Template::Groups*): OG 163 0x2A48E0, AE 221 0x3FE650, AE 240 0x3FE970.
    inline constexpr REL::VariantID MakeContiguous{ 1452043, 2196510 };
}
namespace CollisionMarkerOverlap {
    // vtable slot 0x85 (addrlib on 1.10.163 / 1.11.221 / 1.11.240): TESObjectREFR::InitHavok OG 0x402680,
    // AE 0x50A120; Actor::InitHavok OG 0xD76000, AE 0xC5F600. docs/fixes/collision-marker-overlap.md.
    inline constexpr REL::VariantID RefrInitHavok{ 1576827, 2201042 };
    inline constexpr REL::VariantID ActorInitHavok{ 1338178, 2229704 };
}
// redb al/decomp + original bytes on 1.10.163 /
// 1.11.221 / 1.11.240, each byte-gated before patching (docs/fixes/streamer-stability.md and the papyrus/scaleform docs).
namespace StreamerSlots {
    inline constexpr REL::VariantID FindSlot{ 351502, 2268830 };
    inline constexpr REL::VariantID RunControl{ 166931, 2268844 };
    // Original RunControl lookup: redb/capstone 163 / 221 / 240; AE has an inlined FindSlot.
    inline constexpr std::ptrdiff_t kLookupOgOffset = 0x148;
    inline constexpr std::ptrdiff_t kLookupAeOffset = 0x4F6;
}
namespace StreamerColdList {
    // OG GetEntry (RE::ID::BSSystemFileStreamer::GetEntry) is inlined into AE RunControl.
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
    inline constexpr REL::VariantID ScalarDestroy{ 772883, 2268962 };
    inline constexpr REL::VariantID Prefetch{ 710441, 2268954 };
    // AE shared refcount-release helper contains an inlined PageCache destructor; OG calls BSFile_PageCache::Dtor.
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
namespace ClosestLocAlias {
    // TESQuest::FindLocForAlias: OG 163 0x5dc1e0, AE 221 0x670b70, AE 240 0x670e90.
    inline constexpr REL::VariantID FindLocForAlias{ 853625, 2207806 };
    // TESQuest::GetAliasedLoc(aliasID): OG 163 0x5dd0a0, AE 221 0x671d80, AE 240 0x6720a0.
    inline constexpr REL::VariantID GetAliasedLoc{ 1552479, 2207812 };
    // The "closest to" location alias lookup, `call rel32` then `mov ecx, [rax+0x70]` (capstone 163/221/240).
    inline constexpr std::ptrdiff_t kClosestCallOffsetOg = 0x59C;
    inline constexpr std::ptrdiff_t kClosestCallOffsetAe = 0x7B0;
}
namespace EnglishText {
// void BGSLocalizedString::LoadChunk(TESFile&) reads the current subrecord into the string the form keeps, from the
// plugin or its string file: 1.10.163 0x1B30B0; AE 1.11.240 0x3517C0, same body.
inline constexpr REL::VariantID LocalizedStringLoadChunk{ 952518, 2194235 };
// void BGSLocalizedStringIL::LoadChunk(TESFile&), the same for dialogue responses: 1.10.163 0x1B37A0; AE 1.11.240
// 0x351EE0, same body with ResolveID inlined.
inline constexpr REL::VariantID LocalizedStringILLoadChunk{ 604066, 2194240 };
}
namespace ScaleformHeap {
    // Scaleform::SysAllocMapper::allocMem(segment, size, alignment), OG 163 0x22EF710. NG 984 and AE have the right test.
    inline constexpr REL::ID SegmentAllocOg{ 517428 };
    inline constexpr std::ptrdiff_t kNotFoundTestOffsetOg = 0x2E1;
}
namespace SpellPreload {
    // MagicItem::Preload: OG 163 0x78140, NG 984 0x217610, AE 221 0x26b920, AE 240 0x26bc40.
    inline constexpr REL::VariantID MagicItemPreload{ 68426, 2189833 };
    // The queued task's constructor, OG 163 0x7a000; inlined into Preload from 984 on.
    inline constexpr REL::ID QueuedMagicItemCtorOg{ 747490 };
    // TESModelDB::TESQueuedHandles::AddRequest(TESModel*, const ArgsType&): OG 163 0x1376b0, AE 240 0x2fc220.
    inline constexpr REL::VariantID AddRequest{ 1227170, 2192612 };
    // QueuedFile::QueueMe: OG 163 0x1ca7d50, AE 240 0x17b2d60.
    inline constexpr REL::VariantID QueueMe{ 312704, 2275108 };
    // The `call rel32` to AddRequest and to QueueMe (capstone 163/984/221/240; the last three have the same offsets).
    inline constexpr std::ptrdiff_t kAddRequestCallOffsetOg = 0xC6;
    inline constexpr std::ptrdiff_t kAddRequestCallOffsetAe = 0x18B;
    inline constexpr std::ptrdiff_t kQueueMeCallOffsetOg = 0x170;
    inline constexpr std::ptrdiff_t kQueueMeCallOffsetAe = 0x239;
}
namespace WetnessMaterialFlag {
    // BSShaderData::SetupDataLightingShader: OG 163 0x27be6f0, NG 984 0x200e470, AE 221 0x2163be0, AE 240 0x216b610.
    inline constexpr REL::VariantID SetupDataLightingShader{ 559354, 2316342 };
    // Its unchecked write of the wetness reflections flag (same 11 bytes on 163/984/221/240).
    inline constexpr std::ptrdiff_t kFlagWriteOffsetOg = 0x43B;
    inline constexpr std::ptrdiff_t kFlagWriteOffsetAe = 0x3F9;
}
namespace MenuWaitsForRenderer {
    // UI::ProcessMessages: OG 163 0x2042430, AE 240 0x1a80610 (redb; called from the loading-screen loop before
    // LoadingMenu::Render reaches BSScaleformRenderer::Initialize on both).
    inline constexpr REL::VariantID ProcessMessages{ 239710, 2284754 };
}
namespace ScaleformFirstInit {
    // Main::Swap's first statement calls BSScaleformRenderer::Initialize while the renderer is uninitialised:
    // `call rel32` at +0x24 on 163, 221 and 240 (redb xrefs).
    inline constexpr std::ptrdiff_t kInitializeCallOffset = 0x24;
}
// [Archives] (src/archives): AE ids checked on 1.11.221 and 1.11.240.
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
    // Archive2::ReaderStream::spSource (redb ctor/DoOpen/DoClone: OG 163 size 0x40, AE 240 size 0x48; the fields after
    // it keep their order). Flags: "standard" (zlib) context, platform context, embedded name (BSA).
    // NG 1.10.984 has AE's code but OG's layout here: spSource 0x10, OG flags, Stream refcount +0xC, 32-bit size.
    inline constexpr std::size_t kReaderSourceOg = 0x10;
    inline constexpr std::size_t kReaderSourceAe = 0x18;
    inline constexpr std::uint32_t kReaderStandardFlagOg = 0x100;
    inline constexpr std::uint32_t kReaderStandardFlagAe = 0x400;
    inline constexpr std::uint32_t kReaderPlatformFlagOg = 0x200;
    inline constexpr std::uint32_t kReaderPlatformFlagAe = 0x800;
    inline constexpr std::uint32_t kReaderEmbeddedNameFlagOg = 0x2000;
    inline constexpr std::uint32_t kReaderEmbeddedNameFlagAe = 0x8000;
}
namespace PipboyModel {
    // PlayerCharacter::SetAnimationGraphManagerImpl (OG 1459087, AE 2233263) releases and requests
    // the role-4 Pip-Boy subgraph into player+0x8C8 with these two calls; same arguments on AE 1.11.240.
    inline constexpr REL::VariantID RequestAnimationSubGraph{ 185117, 2236382 };  // (Actor, Manager, Role, keywords, priority, handles, ids)
    inline constexpr REL::VariantID ReleaseSubGraph{ 143557, 2236386 };           // (Actor, handles, bool)
}
// Battle swap (src/music); evidence in docs/re/battle-music.md.
namespace BattleMusic {
    // void BSMusicEvent::ProcessEvent(const BSMusicEvent*): every music add/remove/pause goes through it, CombatManager's
    // battle music included (UpdateCombatMusic, its AE copy inlined in UpdateMainThread, LoadGame, Revert). OG 1.10.163
    // 0x2486D40, AE 1.11.240 0x1DEECD0; both are `mov rdx, rcx; lea rcx, [MESource]; jmp Notify`.
    inline constexpr REL::VariantID ProcessMusicEvent{ 1077896, 2300610 };
    // BGSMusicType* BGSAudio::QBattleMusic(): the battle music default object (BTMS, slot 8). OG 1.10.163 0x82FD60,
    // AE 1.11.240 0x828FA0 (`DefaultObject(8)`, the call in AE UpdateCombatMusic).
    inline constexpr REL::VariantID QBattleMusic{ 172779, 2214787 };
    // BGSAudio::QDeathMusic() (default object 9; OG 0x82FD90, AE 0x828FC0), added by BGSPlayerMusicChanger's
    // BGSActorDeathEvent sink when the player dies, and BGSAudio::QDungeonClearedMusic() (default object 10; OG 0x82FD30,
    // AE 0x828F80), added by BGSLocation::CheckLocationCleared. Both are MMT_ADD through ProcessMusicEvent; nothing removes them.
    inline constexpr REL::VariantID QDeathMusic{ 1489111, 2214788 };
    inline constexpr REL::VariantID QDungeonClearedMusic{ 438275, 2214786 };
}
// World load screens (src/loadscreens); evidence in docs/re/load-screens.md.
namespace LoadScreens {
    // bool TESLoadScreen::CanDisplay(): the screen's conditions on the player. Its one caller on both runtimes is
    // LoadingMenu::PopulateLoadScreens' screen collector (OG 1.10.163 0x4DFF40 from 0x129B7EA; AE 1.11.240 0x5B0010
    // from 0x1069FD6, the collector inlined into ForEachFormOfType AL 2249240). 19 bytes: player read, jmp IsTrue.
    inline constexpr REL::VariantID CanDisplay{ 78520, 2204239 };
}
namespace Clouds {
    // void Clouds::SetBaseTexturesFromWeather(const TESWeather&): puts the weather's cloud texture i on layer i's
    // BSSkyShaderProperty and culls its disabled layers. OG 1.10.163 0x646710, AE 1.11.240 0x6B5950, same body.
    inline constexpr REL::VariantID SetBaseTexturesFromWeather{ 359489, 2208798 };
}
namespace ModelSwap {
    // The two BGSObjectInstanceExtra functions are the QueueData Attach3D and the 8-argument LoadAndAttach3D.
    inline constexpr REL::VariantID LoadAndAttach3D{ 1578610, 2189024 };
    inline constexpr REL::VariantID Attach3D{ 808188, 2189023 };
    inline constexpr REL::VariantID LoadAndAttachAddOn{ 243985, 2194371 };
    inline constexpr REL::VariantID ModelRequest{ 202895, 2275152 };
    inline constexpr REL::VariantID PreviewRequestHandles{ 254525, 2249123 };
    // BSModelDB::QueuedHandles::AddRequest, the queued path placed and dropped refs load through;
    // AE id matched by decompile of TESModelDB::TESQueuedHandles::AddRequest.
    inline constexpr REL::VariantID ModelQueuedAddRequest{ 1436314, 2275160 };
    inline constexpr REL::VariantID ModelExistsIn{ 629469, 2192609 };
}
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
namespace AnimationBridge {
    inline constexpr REL::ID SystemTimeClock{ 689807, 2234046, 2234046 };
    // BipedAnim::RemovePart(BIPOBJECT*, bool queue3DTasks): OG 0x1BDF50 exact_match, AE 1.11.240
    // 0x358AB0 exact_match, same body. For a held WEAP whose 3D hangs from a plain node of the actor it queues a detach
    // of every child of that node (Biped3DDetach), not only the weapon. OG id only in 1.10.163, AE id only in 1.11.x.
    inline constexpr REL::VariantID RemovePart{ 575576, 2194342 };
    // BSModelDB::DBTraits::Create(BSTSmartPointer<BSResource::Stream>&, const char* name, const ArgsType&, NiPointer<NiNode>& root,
    // uint32_t& type): the loader BSModelDB::Demand runs for a path's first demand, callable outside the cache. OG 0x1C8D700,
    // AE 1.11.240 0x17B39B0.
    inline constexpr REL::VariantID CreateModel{ 817372, 2275145 };
    // HitFrameHandler::executeHandler(Actor&, const BSFixedString& payload): the engine's "HitFrame" graph-event
    // handler. OG 0xF6B920 (exact_match 85), AE 0xDFCD90 (bsim 65, decompiles to the same body). It ignores
    // `this`; an empty payload means the actor's current melee equip index. It queues Actor::MeleeAttack.
    inline constexpr REL::ID HitFrame{ 88020, 2235282, 2235282 };
    // kNVSE clip overrides (ClipOverrides.cpp). hkbAnimationBindingWithTriggers* AnimationFileManagerSingleton::
    // GetBindingForClipGeneratorImpl(this, const hkbContext*, hkbClipGenerator*): OG 0x16A6F90 exact_match, AE 1.11.240
    // 0x13689A0 (redb class match; decompiles to the OG body: GetGraphFromContext, context->m_behavior->m_userData,
    // clip + 0x90 animation name, then BSBehaviorGraphSwapSingleton::GetClipGeneratorBinding).
    inline constexpr REL::VariantID GetBindingForClipGenerator{ 684039, 2257432 };
    // BShkbAnimationGraphHelpers::GetGraphFromContext(const hkbContext&): OG 0x1627DA0 exact_match, AE 0x13282E0 bsim (the
    // call at the top of AE GetBindingForClipGeneratorImpl).
    inline constexpr REL::VariantID GetGraphFromContext{ 675502, 2256907 };
    // hkObjectResource* hkSerializeUtil::loadOnHeap(const void*, int, ErrorDetails*, LoadOptions): OG 0x1501130 exact_match
    // (the buffer overload), AE 0x12940B0 (same class; wraps the buffer in a memory reader, calls the stream form).
    inline constexpr REL::VariantID LoadOnHeap{ 1467788, 2256100 };
    // hkbAnimationBindingWithTriggers::hkbAnimationBindingWithTriggers(): OG 0x1878470 exact_match, AE 0x14894E0 callgraph.
    inline constexpr REL::VariantID BindingWithTriggersCtor{ 374483, 2260595 };
    // void BShkbUtils::ConvertAnimationAnnotations(const BSTHashMap<BSFixedString,int>& eventIds, hkbAnimationBindingWithTriggers&,
    // const char* clip, const char* graph): OG 0x1705430 exact_match, AE 1.11.240 0x139A590 (the call after the
    // constructor in AE GetBindingForDynamicClipImpl 0x1368A10, same body: annotation tracks at animation +0x28, 24-byte
    // triggers, "Event.payload" split at the dot). Both callers pass BShkbAnimationGraph::pProjectDBData (+0x370) + 0xA8.
    inline constexpr REL::VariantID ConvertAnimationAnnotations{ 1225653, 2258077 };
    // bool AIProcess::SetupSpecialIdle(Actor&, DEFAULT_OBJECT, TESIdleForm*, bool testConditions, TESObjectREFR*), what
    // CommonLib's PlayIdle calls: OG 0xE35510, AE 1.11.240 0xCFB0D0 (redb function class 169626). CommonLib 98f464a's AE
    // id 2231705 is StopCurrentIdle, so its PlayIdle starts nothing on AE.
    inline constexpr REL::VariantID SetupSpecialIdle{ 1446774, 2231704 };
    // bool BGSAnimationSystemUtils::RunActionOnActorGetFile(Actor&, TESActionData&, BSFixedString& file, bool): OG 0xF921F0
    // exact_match 85, AE 1.11.240 0xE13DD0 bsim 65 (T0 to 1.11.221's ida_names, called by AE SetupSpecialIdle; same body: graph
    // manager or false, uiFlags +0x58 = 1, DoIt vtable slot 5, AnimEvent +0x28, idle +0x48).
    inline constexpr REL::VariantID RunActionOnActorGetFile{ 1073018, 2236389 };
    // void EquippedWeaponData::StopLoopingFireSounds(EquippedWeaponData*): stops hAttackSound/hReverbSound when looping.
    // OG 0xE6F5D0 (exact_match 85, AL 815659), AE 0xD30A80 (bsim 65, AL 2232277, same body). Actor::SetAttackState calls it
    // when the state leaves 16; a graphless gun creature never leaves it, so its loop played on after the burst and death.
    inline constexpr REL::ID StopLoopingFireSounds{ 815659, 2232277, 2232277 };
    // Creature talk clips (TESObjectREFR::TalkingSequenceUpdate's recipe). Actor::SpeakSoundFunction loads the line's lip file into
    // HighProcessData+0x4A0 for any actor with 3D (no FaceGen check) and plays the voice into soundHandle[0] (+0x3CC, same on AE).
    // const LipSynchAnim* AIProcess::GetLipAnim(AIProcess*): null until the lip entry is loaded. OG exact_match, AE exact_match
    // (same body: high +0x10, handle +0x4A0, entry Data +0x20).
    inline constexpr REL::VariantID GetLipAnim{ 378523, 2231859 };
    // bool LipSynchAnim::GetPhonemesForTime(LipSynchAnim*, float seconds, float* out, uint32 count, SEX): OG exact_match; AE 0x36AB20
    // (1.11.240), the function after IsOldVersion (versionNumber +0x2C) as in OG, same signature, 177 vs 175 bytes.
    inline constexpr REL::VariantID GetPhonemesForTime{ 1111855, 2194621 };
    // uint32 BSSoundHandle::GetPlaybackPosition(BSSoundHandle*) in ms: OG manual, AE exact_match (BSAudioManager::GetPlaybackPosition
    // wrapper on both).
    inline constexpr REL::VariantID GetPlaybackPosition{ 115053, 2267069 };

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

    // void Actor::UpdateMovement_Primary(Actor*, float): OG 0xD7CEB0, AE 0xC66910 (the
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

    // void CombatBehaviorContextMelee::CalculateAnimationData(CombatBehaviorContextMelee*): OG 1.10.163 0x11665F0 (exact_match 85);
    // AE 1.11.240 0xF7D1B0 (AL 2243572, body identical: context +0x38/+0x3C min/max distance, +0x48
    // equipment set, 0x30-byte CombatAttackData, calls 0xCD17D0 = GetAttackArray). Callers on both: StartAttack (+0x38/+0x39) and
    // GatherAttackData. AE prologue checked on the installed exe (mov rax, rsp; mov [rax+8], rcx; push rbp; push rdi).
    inline constexpr REL::VariantID CalculateAnimationData{ 891003, 2243572 };
    // bool Actor::GetAttackArray(const Actor*, BSScrapArray<InteractionUtils::InteractionCombatData>&): OG 1.10.163 0xE00340
    // (exact_match 85); AE 1.11.240 0xCD17D0 (AL 2231105, bsim 65, the call in AE CalculateAnimationData; prologue push rbx/rsi/rdi).
    inline constexpr REL::VariantID GetAttackArray{ 849116, 2231105 };
    // bool TESIdleManager::HasAction(TESIdleManager*, const TESObjectREFR*, const BGSAction*): OG 1.10.163 0x5AB380 (exact_match 85);
    // AE 1.11.240 0x64C1F0 (AL 2207277, bsim 61; decompiles to the same body: GetIdleAnimRoot, then the
    // root overrides, NiFormArray lookup at BGSAction+0x28). Callers: CombatAnimation::CanExecute (both overloads) and
    // Actor::CanUseGunState. Prologues checked on the unpacked exes (mov [rsp+18h]/[rsp+10h], rbx; ...; sub rsp, 50h).
    inline constexpr REL::VariantID HasAction{ 574403, 2207277 };
    // bool Actor::CanRangedAttack(const Actor*, BGSEquipIndex): OG 1.10.163 0xE00F60 (AL 525124, 64 bytes); AE 1.11.240
    // 0xCD24F0 (AL 2231131, same body: boolFlags +0x43C bit 0x100000, GetAttackState(index) in {0, 13, 17}, IsAttackReady).
    // Callers on both: CombatBehaviorGunFire/GunBurstFire/GunFireCharge/BowAttack::Enter, BGSProcedureUseWeapon::ProcessHigh.
    inline constexpr REL::VariantID CanRangedAttack{ 525124, 2231131 };
    // bool Actor::GetFireLocationOffset(Actor*, BGSEquipIndex, const ActorStance&, const NiPoint2& aimAngles, NiPoint3& offset):
    // OG 1.10.163 0xE045E0 (AL 210509), AE 1.11.240 0xCD61F0 (AL 2231168, same body: EquippedWeaponData::
    // GetFireLocationData(stance key), false + zero offset without it). Callers on both: AIProcess::UpdateGunState,
    // Actor::GetCurrentFireLocation, CombatProjectileAimController::CalculateFireLocationOffset.
    inline constexpr REL::VariantID GetFireLocationOffset{ 210509, 2231168 };
}
// OG ids are exact matches; AE ids come from decompilation and match redb's cross-version class.
namespace Bows {
    // STAGGER_MAGNITUDE HitData::CalculateStagger(HitData*, Actor* aggressor, Actor* target). OG exact_match;
    // AE 2236854 is the bsim match whose only caller is HitData::InitializeHitData (AE 2236843), as on OG.
    inline constexpr REL::VariantID CalculateStagger{ 271587, 2236854 };
    inline constexpr REL::VariantID HitCopy{ 123210, 2236860 };                     // HitData::Copy
    inline constexpr REL::VariantID HitDestroy{ 1292566, 2236841 };                 // HitData::~HitData
    // AIProcess::SetStaggerMagnitude. AE 0xD01600 writes the same middle-high +0x35C float as OG.
    inline constexpr REL::VariantID SetMagnitude{ 820386, 2231846 };
    inline constexpr REL::VariantID BlockDrain{ 1015274, 2209016 };                 // CombatFormulas::CalcBlockActionPointsDrain
    inline constexpr REL::VariantID IsBashing{ 113793, 2231126 };                   // Actor::IsBashing
    inline constexpr REL::VariantID WeaponEquipIndex{ 652104, 2231095 };            // Actor::GetWeaponEquipIndex. AE by callers (AimAtTarget, Arrow*Handler)
}
namespace HandCasting {
    inline constexpr REL::VariantID StartCharge{ 873891, 2226329 };         // MagicCaster::
    inline constexpr REL::VariantID StartCast{ 1219769, 2226331 };          // MagicCaster::
    inline constexpr REL::VariantID ReleaseCast{ 549963, 2226293 };         // MagicCaster::
    inline constexpr REL::VariantID InterruptCast{ 788485, 2226294 };       // MagicCaster::
    inline constexpr REL::VariantID GetMagicNode{ 392772, 2226058 };        // ActorMagicCaster::
    // ActorMagicCaster::GetIsDualCasting (uiFlags & 1). exact_match75 on OG and AE, same 10-byte body.
    inline constexpr REL::VariantID GetIsDualCasting{ 587287, 2226065 };
    // Actor::CanCast(CastingSource): the combat AI's check before a hand cast. Same body in OG and AE.
    inline constexpr REL::VariantID CanCast{ 1388635, 2231135 };
    // CombatInventory::VerifyEquippedItems, once a second for every fighter. AE unnamed in redb: the one function that
    // calls AIProcess::GetEquippedItem, Actor::GetUnarmedWeapon and BGSEquipType::GetEquipSlotForForm, as in OG.
    inline constexpr REL::VariantID VerifyEquippedItems{ 986368, 2238372 };
    // Actor::GetFireLocationOffset. AE callgraph-named: the first call of CalculateFireLocationOffset, as in OG.
    inline constexpr REL::VariantID FireLocationOffset{ 210509, 2231168 };
    inline constexpr REL::VariantID HandleRightAttack{ 300076, 2234896 };   // AttackBlockHandler::HandleRightAttackEvent; AE same body in redb
    // Projectile::Launch(handle*, const ProjectileLaunchData&). AE has no name in redb: it is the call
    // TESDataHandler::CreateProjectileAtLocation (2192305) makes after building the launch data, as OG, with the
    // same projectile-type switch.
    inline constexpr REL::VariantID LaunchProjectile{ 1452334, 2236958 };
    // SourceActionMap::DoAction(Actor*, DEFAULT_OBJECT). OG exact_match. AE 2226114 is redb callgraph-named; same body
    // (ActionInput + TESActionData::DoIt, result 0) and the same callers (the ActorMagicCaster Request/Charge/Ready/
    // Cast/Interrupt impls, FailCast, the casting animation helpers).
    inline constexpr REL::VariantID SourceActionDoAction{ 816575, 2226114 };
    // Actor::GetMagicCastingSource(const BGSEquipSlot*) and (BGSEquipIndex): 6-byte `return 1` stubs (FO4 dropped
    // the left hand). Actor::GetMagicEquipSlot(CastingSource) returns the default equip index's slot. OG manual95;
    // AE callgraph45, checked: same bodies and the same caller sets (DoEquip/DoUnequip, ToggleEquipSpell,
    // CombatInventoryItemMagic; DoHitMe, UnequipObject, the strike-enchantment lambda; EquipSpell, GetDesiredEquipSlot).
    inline constexpr REL::VariantID CastingSourceForSlot{ 1255266, 2718366 };
    inline constexpr REL::VariantID CastingSourceForIndex{ 111722, 2718367 };
    inline constexpr REL::VariantID MagicEquipSlot{ 377702, 2231265 };
    // Actor::CombatHit's per-enchantment lambda (closure: Actor*, BGSEquipIndex*, target**, weapon**). Manual95 both.
    inline constexpr REL::VariantID StrikeEnchantment{ 945838, 2231208 };
    // ExtraDataList::SetCurrentCharge(float). OG exact_match (1.10.163 0x87160). AE 2190127 (1.11.240 0x27B710) is unnamed in
    // redb: the callee of AE TESObjectREFR::SetCurrentCharge 2202602 at the same spot, same body (ExtraCharge 0x28, +0x18).
    inline constexpr REL::VariantID SetCurrentCharge{ 648722, 2190127 };
    // staffRelease. MagicCaster::CastSpellImmediate(MagicItem*, bool noHitEffectArt, TESObjectREFR* target, float
    // effectiveness, bool hostileEffectivenessOnly, float magnitudeOverride, Actor* blame), vfunc 2: OG 0xC63390
    // exact_match, AE 1.11.240 0xB823D0 exact_match. It sets the desired target only when one is passed.
    inline constexpr REL::VariantID CastSpellImmediate{ 152390, 2226290 };
    // MagicCaster::SetDesiredTarget(TESObjectREFR*): null stores the invalid handle. OG 0xC66310 exact_match, AE 1.11.240
    // 0xB85810 bsim. FireProjectileFromSource aims at this target.
    inline constexpr REL::VariantID SetDesiredTarget{ 1329374, 2226311 };
    // MagicCaster::PrepareCastingSounds(MagicItem*) and PlayReleaseSound(MagicItem*): NonActorMagicCaster::CastSpellImmediate
    // runs both after the base immediate cast, which plays no sound. OG 0xC668F0 / 0xC67CF0, AE 1.11.240 0xB85E30 / 0xB873C0,
    // exact_match on both.
    inline constexpr REL::VariantID PrepareCastingSounds{ 1433285, 2226324 };
    inline constexpr REL::VariantID PlayReleaseSound{ 1013036, 2226340 };
}
namespace ChildWorldLod {
    // BGSTerrainNode::CheckIntersectsLoadedRange (OG 0x7C5FA0, AE 1.11.221 0x7DABA0, 1.11.240 0x7DAEB0,
    // 197 bytes each) clears the node's loaded-range flag 0x4000 unless pManager->pWorld == TES::GetWorldSpace(tes);
    // without that flag BGSTerrainNode::Update never runs UpdateBlockVisibility, the per-cell hide of level-4 object
    // LOD. redb xrefs: `call TES::GetWorldSpace` at +0x1B on all three. Evidence: docs/status/tes.md.
    inline constexpr REL::VariantID CheckIntersectsLoadedRange{ 663765, 2213659 };
    inline constexpr std::ptrdiff_t kGetWorldSpaceCallOffset = 0x1B;
    // AE only: BGSTerrainNode::Update (1.11.221 0x7D9A80, 1.11.240 0x7D9D90) inlines the same check, with its
    // `call TES::GetWorldSpace` at +0x3B on both (redb xrefs); only BGSTerrainManager::Update still calls the
    // function. OG 1.10.163's BGSTerrainNode::Update (0x7C51B0) calls CheckIntersectsLoadedRange instead.
    inline constexpr REL::ID TerrainNodeUpdateAE{ 2213650 };
    inline constexpr std::ptrdiff_t kNodeUpdateGetWorldSpaceCallOffsetAE = 0x3B;
    // BGSTerrainManager::Update (OG 0x7C1800, AE 1.11.221 0x7D6A40, 1.11.240 0x7D6D50) places the LOD root, object LOD
    // and the LOD view position at minus the current exterior world's map offset. Its `call TES::GetWorldSpace` at +0x20B
    // OG / +0x25B AE is only read at 0x1C0-0x1C8 (the offset) before rax is reused, on all three.
    inline constexpr REL::VariantID TerrainManagerUpdate{ 1011681, 2213602 };
    inline constexpr std::ptrdiff_t kMapOffsetCallOg = 0x20B;
    inline constexpr std::ptrdiff_t kMapOffsetCallAe = 0x25B;
    // TES::GetWorldSpace (OG 0xF7A80, AE 1.11.221 0x2D0100, 1.11.240 0x2D0420), the call the gate checks.
    inline constexpr REL::VariantID GetWorldSpace{ 778800, 2192045 };
}
namespace ObjectCloth {
    // TESObjectREFR::InitHavok (OG 0x402680 exact_match; AE 1.11.221 0x509E00, 1.11.240 0x50A120 exact_match):
    // `xor r9d, r9d` (no skeleton root) at +0x58C OG / +0x5FB AE, then `call BSClothUtils::CreateClothFor3d` at
    // +0x59E OG / +0x60D AE. docs/fixes/object-cloth.md.
    inline constexpr REL::VariantID InitHavok{ 1576827, 2201042 };
    inline constexpr std::ptrdiff_t kCreateClothCallOg = 0x59E;
    inline constexpr std::ptrdiff_t kCreateClothCallAe = 0x60D;
    // BSClothUtils::CreateClothFor3d(NiAVObject& cloth3d, const char* model, const NiTransform& root, NiAVObject* skeletonRoot):
    // OG 0x1DAAE30 exact_match; AE 0x18A2AC0 / 0x18A2F80, the InitHavok call target on both.
    inline constexpr REL::VariantID CreateClothFor3d{ 1322043, 2278338 };
    // BSClothExtraData::SetWorld(hclBSWorld*): OG 0x1DA6C30 exact_match; AE 0x18A08E0 / 0x18A0DA0, InitHavok's call after
    // TESObjectCELL::GetbhkWorld on both.
    inline constexpr REL::VariantID SetWorld{ 19064, 2278307 };
    // BipedAnim::AttachBipedWeapon(const BGSObjectInstanceT<TESObjectWEAP>&, BGSEquipIndex): OG 0x1C0040 exact_match;
    // AE 0x35AB20 / 0x35AE40, called twice by TESObjectREFR::AttachWeapon on every runtime.
    inline constexpr REL::VariantID AttachBipedWeapon{ 788361, 2194353 };
    // AttachModsForBipedObject(BIPED_OBJECT, Actor&, NiNode* attachNode, const ArgsType&, bool firstPerson,
    // const BGSObjectInstance&, HandleListHead*): OG 0x1C4CD0 exact_match; AE 1.11.221 0x35F230 / 1.11.240 0x35F550,
    // same prologue on all three. Called by BipedAnim::LoadBipedParts and LoadAndAttachAddOn.
    inline constexpr REL::VariantID AttachModsForBipedObject{ 291335, 2194392 };
    // AIProcess::RefreshClothExtraDataCache(const Actor&): OG 0xE78FB0; AE 1.11.221 0xD3B090 / 1.11.240 0xD3B420.
    inline constexpr REL::VariantID RefreshClothExtraDataCache{ 340568, 2232486 };
}
namespace ClothOffScreen {
    // ProcessLists::UpdateClothLOD(Actor&, float distSqr, float invThreads, uint32_t& count, float& timing): OG 0xF0CC10
    // exact_match; AE 1.11.221 0xDB36B0 / 1.11.240 0xDB3A40, same body (the BSClothExtraData::SetWorld caller right after
    // RunActorPrePhysicsUpdates, 2234078, as on OG). The per-cloth loop tests visibility at +0x2EE OG / +0x34C AE; its "no cloth
    // world" branch lands at +0x351 OG / +0x3B7 AE. docs/fixes/cloth-off-screen.md.
    inline constexpr REL::VariantID UpdateClothLOD{ 440241, 2234079 };
    inline constexpr std::ptrdiff_t kVisibleTestOg = 0x2EE;
    inline constexpr std::ptrdiff_t kVisibleTestAe = 0x34C;
    inline constexpr std::ptrdiff_t kNoWorldOg = 0x351;
    inline constexpr std::ptrdiff_t kNoWorldAe = 0x3B7;
}
// Music events go through BattleMusic::ProcessMusicEvent, as vanilla's do.
namespace MusicContinuity {
    // BGSPlayerMusicChanger's BSTEventSink<BGSActorCellEvent> vtable. CommonLib only carries AE ids;
    // OG RVA 0x2D33EE8, NG 1.10.984 0x235A2E0 (slot 1 = ProcessCellEvent), AE resolves 1.11.137-240.
    inline constexpr REL::VariantID PlayerMusicChangerCellSinkVtable{ 1116857, 2731040, 4824099 };
    // BGSPlayerMusicChanger::ProcessEvent(const BGSActorCellEvent&, ...), that vtable's slot 1: OG 1.10.163 0xE8FF20,
    // AE 1.11.221 0xD4CC70 / 1.11.240 0xD4D000.
    inline constexpr REL::VariantID ProcessCellEvent{ 683186, 2232681 };
    // TESObjectCELL::GetMusicType: OG 1.10.163 0x3B50F0; AE 1.11.221 0x4CAEA0.
    inline constexpr REL::VariantID CellGetMusicType{ 445431, 2200270 };
}
namespace CombatInventory {
    // bool CombatInventory::AddCompositeItem(const BGSObjectInstance& weapon, TESForm* ammo): OG 0x1041A90 exact_match;
    // AE 1.11.221 0xEA8660 / 1.11.240 0xEA89F0 (bsim 65, same body). Calls AddRangedWeapon only when the weapon's ammo is
    // `ammo`. AddRangedWeapon(const BGSObjectInstanceT<TESObjectWEAP>&, TESAmmo*): OG 0x1041E40 manual95; AE 0xEA8A90 /
    // 0xEA8E20, AddCompositeItem's call target on both. Both read the actor through CombatController +0x68/+0x178.
    inline constexpr REL::VariantID AddCompositeItem{ 1191310, 2238356 };
    inline constexpr REL::VariantID AddRangedWeapon{ 179476, 2238360 };
}
namespace Workbench {
    // WorkbenchMenuBase::BuildSharedContainer(); AE by call-sequence match.
    inline constexpr REL::VariantID BuildSharedContainer{ 589226, 2224943 };
    // BGSInventoryList::AddItem(const BGSInventoryItem&), CopyInventoryList's per-item call. OG 1.10.163
    // 0x1ABA00; AE by bsim, 1.11.240 0x34DAF0, same body and called by CopyInventoryList.
    inline constexpr REL::VariantID AddInventoryItem{ 29892, 2194161 };
}
namespace Physics {
// Chooses which contact points two touching convex shapes keep, among them last step's. Not in 1.10.163.
inline constexpr REL::VariantID ReduceManifold{ 0, 2261811 };
// bhkMultithreadedSystem::InitMTSystem, and where it gives its new thread pool four workers.
inline constexpr REL::VariantID InitMTSystem{ 1189995, 2278447 };
inline constexpr std::ptrdiff_t kWorkersOg = 0x15A;
inline constexpr std::ptrdiff_t kWorkersAe = 0x13E;
// hknpSolverBuildJacobianFromAtomsNotContact (joints, ragdolls, motors). Its two joint-angle 2pi loops end in a `jb loop`
// at these offsets, the same on 1.11.221 and 1.11.240. 1.10.163's copy (1425267) leaves the loop on a NaN.
inline constexpr REL::VariantID BuildJacobiansNotContact{ 0, 2263389 };
inline constexpr std::array<std::ptrdiff_t, 2> kAngleWrapBranches{ 0x2376, 0x3045 };
}
namespace Weather {
// BSPrecomputedVisibility::MultiCellVisibilityData::DoQuery: what the frame draws with precomputed visibility, and what its rain
// mask does when asked for rain.
inline constexpr REL::VariantID DoQuery{ 903843, 2317368 };
// bool TESObjectLAND::GetLandHeight(const NiPoint3&, float&).
inline constexpr REL::VariantID GetLandHeight{ 174422, 2200056 };
}
namespace LightLOD {
// DrawWorld::pCamera, the camera the world is drawn with, and whether TAA jitters it.
inline constexpr REL::VariantID WorldCamera{ 1444212, 2712877 };
inline constexpr REL::VariantID EnableTAA{ 460417, 2704658 };
}
namespace StoreHudColors {
// The title menu calls these as the Creations menu opens and closes (AE 1.11.240 0xB08AB0 / 0xB08BE0): keep the HUD and
// workbench colors and make them white; put them back. OG and NG have neither.
inline constexpr REL::ID Whiten{ 0, 0, 4483090 };
inline constexpr REL::ID Restore{ 0, 0, 4483091 };
}
namespace InventoryPreview {
// Inventory3DManager's constructor/destructor.
inline constexpr REL::VariantID Construct{ 544927, 2249082 };
inline constexpr REL::VariantID Destroy{ 1035292, 2249083 };
// Inventory3DManager::RotateModel(const NiPoint2&).
inline constexpr REL::VariantID RotateModel{ 1210026, 2249111 };
// nsInventory3DManager::CalcWorldBound(NiAVObject*, NiBound&).
inline constexpr REL::VariantID CalcWorldBound{ 780608, 2249129 };
// Inventory3DManager::SetupItemForDisplay's bound pass: the lambda it hands BSVisit::TraverseScenegraphGeometries
// (OG 1.10.163 0x128F200, AE 1.11.240 0x1062410).
inline constexpr REL::VariantID SetupBoundGeometry{ 591076, 2249154 };
// The node walks of CalcWorldBound and SetupItemForDisplay, each with two BSstristr calls on the node's name.
// OG 1.10.163 0x128EC60 / 0x128F020 are the walks' lambdas; AE 1.11.240 0x1061C80 / 0x1061B20 inline them.
inline constexpr REL::VariantID CalcWorldBoundNodes{ 659887, 2249135 };
inline constexpr REL::VariantID SetupNodes{ 86370, 2249134 };
inline constexpr std::array<std::ptrdiff_t, 2> kNameSearchOg{ 0x66, 0x83 }, kNameSearchAe{ 0x79, 0x96 };
inline constexpr REL::VariantID BSstristr{ 543589, 2189280 };
// VatsEffectControl::AddTarget(const BSTSmartPointer<VatsEffectTarget>&), VatsEffectTarget's destructor and the
// control's targets (a BSTArray).
inline constexpr REL::VariantID VatsAddTarget{ 126855, 2194806 };
inline constexpr REL::VariantID VatsTargetDestroy{ 1073050, 2194797 };
inline constexpr REL::VariantID VatsTargets{ 385501, 2689806, 4797095 };
}
namespace PowerArmor {
// From B21_PowerArmor. bhkNPCollisionObject::ResetSim(NiAVObject*, bool), called by Papyrus SetPosition/MoveTo
// (GameScript MoveObjectTo) after writing a loaded object's root transform. OG: exact match on 1.10.163; AE: exact
// match on 1.11.240, same body on both.
inline constexpr REL::VariantID ResetSim{ 358157, 2277966 };
}
}
