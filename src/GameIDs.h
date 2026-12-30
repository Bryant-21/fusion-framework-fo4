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
namespace Graph {
    inline constexpr REL::VariantID OncePerLoad{ 960849, 2258055 };        // BShkbUtils::PerformOncePerLoadBehaviorOperations
    inline constexpr REL::VariantID SubgraphLoaded{ 1368301, 2258198 };    // BSSubBehaviorGraphSingletonData::OnLoadFinished
    inline constexpr REL::VariantID BehaviorActivate{ 1419303, 2260425 };  // hkbBehaviorGraph::activate(const hkbContext&)
    inline constexpr std::size_t ContextRootBehavior = 0x08, ContextBehavior = 0x10;  // hkbContext
    inline constexpr std::size_t CharacterBehavior = 0x80;                            // hkbCharacter::m_behaviorGraph
    // BShkbAnimationGraph::CharacterInstance, sphkbBehaviorGraph, uiHolderID (an actor's own graph: its TESObjectREFR*)
    inline constexpr std::size_t GraphCharacter = 0x1C8, GraphRootBehavior = 0x378, GraphHolder = 0x380;
    // hkbBehaviorGraph::m_data, m_variableValueSet, m_internalToRootVariableIdMap
    inline constexpr std::size_t BehaviorData = 0xC8, BehaviorValues = 0x110, BehaviorToRootVariable = 0x178;
    // hkbBehaviorGraphData::m_variableInfos, m_characterPropertyInfos, m_eventInfos, m_variableInitialValues, m_stringData
    inline constexpr std::size_t DataVariableInfos = 0x20, DataPropertyInfos = 0x30, DataEventInfos = 0x40, DataInitialValues = 0x60,
                                 DataStrings = 0x68;
    // hkbBehaviorGraphStringData
    inline constexpr std::size_t StringsEventNames = 0x10, StringsVariableNames = 0x30, StringsPropertyNames = 0x40;
    // hkbVariableValueSet::m_wordVariableValues, m_variantVariableValues
    inline constexpr std::size_t ValueWords = 0x10, ValueVariants = 0x30;
    // BSSmallArray of behaviours (BSSubBehaviorGraphSingletonData::SharedData.LoadedSubBehaviorA and OncePerLoad's first
    // argument): capacity word, storage (inline while the capacity is negative), count.
    inline constexpr std::size_t LoadedBehaviors = 0x108;
    inline constexpr std::size_t SmallArrayStorage = 0x08, SmallArrayCount = 0x10;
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
    // void HUDRollover::RefreshRolloverIconsFromMappings(): the same for the activate prompt; its second call is ReadyWeapon's.
    // OG 0xAB1F30, NG 1.10.984 0x9C9570, AE 1.11.240 0xA1D120, the call at the same offset on NG and AE.
    inline constexpr REL::VariantID RefreshRolloverHints{ 172977, 2222002 };
    inline constexpr REL::Offset SecondHintCall{ 0xC3, 0x96 };
    // The reference ActivateHandler and ReadyWeaponHandler act on.
    inline constexpr REL::VariantID ViewCaster{ 1261078, 2690449, 4797738 };
    inline constexpr REL::VariantID QActivatePickRef{ 345895, 2219544 };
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
namespace FlightDetail {
    // BGSTerrainNode::RefreshSettings: copies the [TerrainManager] settings into the statics below, the block distances
    // squared. It opens every BGSTerrainManager::Update. 1.10.163 0x7C7070, 1.10.984 0x788630, 1.11.221 0x7DBDA0,
    // 1.11.240 0x7DC0B0. The static between maximum and split is the tree distance.
    inline constexpr REL::VariantID RefreshSettings{ 18053, 2213671 };
    inline constexpr REL::VariantID BlockLevel0Distance{ 153295, 2693307, 4800599 };
    inline constexpr REL::VariantID BlockLevel1Distance{ 1053900, 2693308, 4800600 };
    inline constexpr REL::VariantID BlockLevel2Distance{ 372452, 2693309, 4800601 };
    inline constexpr REL::VariantID BlockMaximumDistance{ 1273374, 2693310, 4800602 };
    inline constexpr REL::VariantID SplitDistance{ 1492995, 2693312, 4800604 };
}
namespace PrevisGuard {
    // TESDataHandler::ConstructObject's test of a loaded reference or LAND against its cell's bake date; a newer record
    // drops the cell's precombines and previs. (TESFile* const* const* file, TESForm* child, TESObjectCELL* cell): 1.10.163 0x11EDC0,
    // 1.10.984 0x29CE20, 1.11.240 0x2F1370; the same first 59 bytes on all three.
    inline constexpr REL::VariantID ClearOutOfDateData{ 230522, 2192406 };
    // The rest in the order 1.10.163, 1.10.984, 1.11.221, 1.11.240.
    // TESObjectCELL::Load(TESFile*), one CELL record of one plugin: 0x3AD0E0, 0x46E5E0, 0x4C2460, 0x4C2780. TESWorldSpace::LoadCell
    // reads all of them again each time an outdoor cell loads, an interior's are read once, at startup.
    inline constexpr REL::VariantID LoadCellRecord{ 165674, 2200163 };
    // TESObjectCELL::ClearPreCalcedData(): 0x3BCFC0, 0x47FC30, 0x4D3AB0, 0x4D3DD0. Called by the check above, and by LoadCell when
    // the last plugin is no master and the cell had no bake date before the load.
    inline constexpr REL::VariantID ClearPreCalcedData{ 1444398, 2200368 };
    // BGSCombinedCellGeometryDB::ModelDB::QueuedHandles::AddRequest(const char* path, const ArgsType&) -> error code:
    // 0x35C540, 0x42F090, 0x482EC0, 0x4831E0
    inline constexpr REL::VariantID RequestMergedMesh{ 838348, 2199257 };
    // TESObjectCELL::AddReference(TESObjectREFR*, bool on top): 0x3DF920, 0x494880, 0x4E87D0, 0x4E8AF0
    inline constexpr REL::VariantID AddReference{ 128520, 2200618 };
}
namespace MergedScenery {
    // Order of the addresses: 1.10.163, 1.10.984, 1.11.221, 1.11.240. The last three hold the same code.
    // BGSCombinedCellGeometryDB::LoadTask::CreateData() -> Data*: 0x369150, 0x436D90, 0x48ABC0, 0x48AEE0
    inline constexpr REL::VariantID CreateCombinedData{ 1419696, 2199353 };
    // TESObjectCELL::RegisterCombinedObjectVisibility(): 0x3B46B0, 0x476610, 0x4CA490, 0x4CA7B0
    inline constexpr REL::VariantID RegisterCombinedVisibility{ 1274329, 2200258 };
    // TESObjectCELL::UnregisterCombinedObjectVisibility(): 0x3B4830, 0x476770, 0x4CA5F0, 0x4CA910
    inline constexpr REL::VariantID UnregisterCombinedVisibility{ 728859, 2200259 };
    // BSPreCulledObjects::UpdateIDto3DMap(uint32 id, NiAVObject*), null removes: 0x2809160, 0x20503C0, 0x21A5B30, 0x21AD560
    inline constexpr REL::VariantID UpdateIDto3DMap{ 1162647, 2317305 };
    // MultiCellVisibilityData* (a pointer): 0x58D0AA8, 0x2E66610, 0x30DDAC0, 0x30E8B40
    inline constexpr REL::VariantID MultiCellVisibilityData{ 787073, 2689095, 4796381 };
    // MultiCellVisibilityData::RegisterDynamicObject(NiAVObject*): 0x27AF460, 0x2055DE0, 0x21AB550, 0x21B2F80
    inline constexpr REL::VariantID RegisterDynamicObject{ 272586, 2317373 };
    // MultiCellVisibilityData::UnregisterDynamicObject(NiAVObject*): 0x27AF590, 0x2055F10, 0x21AB680, 0x21B30B0
    inline constexpr REL::VariantID UnregisterDynamicObject{ 697930, 2317374 };
    // void (const TESObjectREFR*): has an attached reference checked for visibility each frame, unless the visibility file lists it.
    inline constexpr REL::VariantID RegisterForVisibility{ 1423547, 2201027 };
    // BSFadeNode's constructor.
    inline constexpr REL::VariantID FadeNodeCtor{ 668955, 2316455 };
    // The step of BGSStaticCollection::Build3D that adds all copies of one part: 0x2FEBA0, 0x3E9D90, 0x43DBC0, 0x43DEE0
    inline constexpr REL::VariantID CollectionPart{ 1568735, 2197684 };
    // BSModelDB::Demand(const char* file, handle&, const args&): 0x1C8DF60, 0x16990B0, 0x17B3E30, 0x17B4240
    inline constexpr REL::VariantID DemandModel{ 1066398, 2275153 };
    // 1.10.163: BSVisDB::DBTraits::Create(stream&, const char* name, const args&, CellVisibilityData smart pointer&), 0x27B6540. Later versions
    // never call theirs (2318159); all four loaders call the database's copy of it instead, (db, stream&, name, args, entry): 0x2088FA0, 0x21DE710, 0x21E6140
    inline constexpr REL::VariantID CreateVisibility{ 1529677, 2318178 };
    // BSTSmartPointer<CellVisibilityData>::operator=(CellVisibilityData*): 0x27B84D0, 0x2088D00, 0x21DE470, 0x21E5EA0
    inline constexpr REL::VariantID AssignVisibility{ 294, 2318174 };
    // TESObjectCELL::LoadAndAttachVisibilityData(): 0x3BE5F0, 0x481440, 0x4D52C0, 0x4D55E0
    inline constexpr REL::VariantID AttachVisibility{ 558001, 2200383 };
    // TESObjectCELL::AttachToWorld(NiNode*): 0x3B1AF0, 0x4737A0, 0x4C7620, 0x4C7940
    inline constexpr REL::VariantID AttachCell{ 1105920, 2200231 };
}
namespace StuckLod {
    // TES::GetExteriorBufferSize (iExteriorBufferSize:General), called, never hooked: 1.10.163 0xFCF00, 1.10.984 0x2822B0,
    // 1.11.221 0x2D5E80, 1.11.240 0x2D61A0. The same 7 bytes everywhere, called by SkipVisibleDistantFadeForLoadedCells.
    inline constexpr REL::VariantID ExteriorBufferSize{ 185983, 2192113 };
}
namespace VisibilityChanges {
    // MultiCellVisibilityData::Update(bool): 1.10.163 0x27AF6C0, 1.10.984 0x2056040, 1.11.221 0x21AB7B0, 1.11.240 0x21B31E0.
    // Holds the lock at +0x38 that RegisterDynamicObject and UnregisterDynamicObject (MergedScenery) take too.
    inline constexpr REL::VariantID Update{ 1122344, 2317375 };
}
namespace SunShadowCasters {
    // Builds the receiver mask that decides which objects can cast a sun (or rain) shadow the camera sees: 1.10.163
    // 0x28AA810, 1.10.984 0x2106F20, 1.11.221 0x225C600, 1.11.240 0x2264030. Its only callers are two calls in
    // MultiCellVisibilityData::DoQuery: 0x27AE4B0 / 0x2054DE0 / 0x21AA550 / 0x21B1F80.
    inline constexpr REL::VariantID BuildMask{ 615165, 2319585 };
    inline constexpr REL::VariantID DoQuery{ 903843, 2317368 };
    // Tests a box against the depth picture, the third pointer of the mask call's visibility argument: 1.10.163 0x28B8BA0,
    // 1.10.984 0x2111D50, 1.11.221 0x2267430, 1.11.240 0x226EE60. 0 = hidden.
    inline constexpr REL::VariantID SeesBox{ 29920, 2319633 };
    inline constexpr std::ptrdiff_t kSunCallOg = 0x50D;
    inline constexpr std::ptrdiff_t kSunCallAe = 0x5C2;
    inline constexpr std::ptrdiff_t kRainCallOg = 0x83B;
    inline constexpr std::ptrdiff_t kRainCallAe = 0x8F7;
}
namespace SceneRepairs {
    // All read on 1.10.163, 1.10.984, 1.11.221 and 1.11.240.
    // MultiCellVisibilityData::DoQuery: what the frame draws with precomputed visibility, and what its rain mask does when
    // asked for rain. Its caller asks BSPreCulledObjects::QEnabled again right after it.
    inline constexpr REL::VariantID DoQuery{ 903843, 2317368 };
    // BSPreCulledObjects, end of DrawWorld::End: empties the lists of visible objects.
    inline constexpr REL::VariantID EndFrame{ 786766, 2317312 };
    // BSTaskJobber::AttachTask(Task*): false when another thread holds the queue.
    inline constexpr REL::VariantID AttachTask{ 1327994, 2269113 };
    // BSPrecomputedVisibility::SetAccurateOcclusionThreshold(float), called by PlayerCharacter::UpdateCamera.
    inline constexpr REL::VariantID SetFineReach{ 532593, 2317395 };
    // Query::queryPortalVisibility; the game passes no object limits.
    inline constexpr REL::VariantID SearchVisibility{ 92791, 2319614 };
    // Main::OnIdle asks once for each cell the player enters whether its merged scenery and its visibility are there, and
    // on a no opens the loading menu and empties the load queue.
    inline constexpr REL::VariantID OnIdle{ 633524, 2228917 };
    // 0 ready, 6 on its way, 1 missing or never asked for.
    inline constexpr REL::VariantID CheckCombinedGeometry{ 580132, 2199266 };
    // BSGraphics::Renderer::ProcessCommandBuffer(char**).
    inline constexpr REL::VariantID ProcessCommandBuffer{ 673619, 2276979 };
    // BSDFCompositeShaderEnvmapAccumulator::Init and its table of cubes.
    inline constexpr REL::VariantID InitReflections{ 826782, 2318983 };
    inline constexpr REL::VariantID ReflectionSlots{ 968076, 2713245 };
    // The frame in which a list of recorded draws was last full.
    inline constexpr REL::VariantID DrawOverflowFrame{ 1508868, 2713111 };
    // Six counters of objects for the early depth pass, one behind the other, set to 0 at Swap.
    inline constexpr REL::VariantID EarlyDepthCounts{ 844802, 2704458 };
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
namespace FaceShapeRace {
    // The table of the NPCs' face bone slider strengths, TESNPC to float (OG 0x3715370, AE 1.11.240 0x2F092B0);
    // docs/fixes/face-shape-race.md. Erase and Insert are functions of their own from 1.10.984 on (AE 0x667430 / 0x6637B0).
    inline constexpr REL::ID Erase{ 2207675 };
    inline constexpr REL::ID Insert{ 2207568 };
    // TESNPC::ClearData, 1.10.163 only (0x5AEF10): it holds a copy of Erase.
    inline constexpr REL::ID ClearData{ 988487 };
}
namespace ConvertedFaces {
    // BSFaceGenManager::CheckNPCUsesPreCalcFace(TESNPC*): OG 163 0x679B20, NG 984 0x68B900, AE 221 0x6DF080, AE 240 0x6DF3A0.
    inline constexpr REL::VariantID UsesReadyFace{ 969238, 2209308 };
}
namespace Mannequins {
    // TESObjectARMA::AddToBiped(armor instance, biped, sex); only TESObjectARMO::AddToBiped calls it. OG 163 0x32EE10, NG 984 0x40B120, AE 240 0x45F270.
    inline constexpr REL::VariantID AddToBiped{ 323600, 2198458 };
    // GameScript::ObjectBindPolicy::ResolveNPCTemplate(handle): an NPC takes the scripts of its script template.
    inline constexpr REL::VariantID ResolveScriptTemplate{ 215062, 2250485 };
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
namespace TalkingObjects {
    // TESObjectREFR::VoiceSoundFunction(sound, topic, target, output, category): OG 163 0x3EE470, NG 984 0x4A0640, AE 240 0x4F48A0.
    inline constexpr REL::VariantID Speak{ 152447, 2200742 };
}
namespace PlayerNameInLines {
    // DialogueResponse::DialogueResponse(topic, info, speaker, response, quest): OG 163 0xCA1BF0, NG 984 0xB3ACD0, AE 240 0xBAE620.
    // Its only caller is DialogueItem's constructor.
    inline constexpr REL::VariantID ConstructLine{ 755245, 2227131 };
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
namespace SafeSaves {
    // BGSSaveLoadManager::SaveGameOnMemory(BGSSaveLoadFile*, int, uint32, bool): writes the whole save to <name>.fos.tmp.
    // RVAs: 1.10.163 0xCED400, 1.10.984 0xB77C30, 1.11.221 0xBF91A0, 1.11.240 0xBF9530.
    inline constexpr REL::VariantID SaveGameOnMemory{ 488418, 2228037 };
    // BGSSaveLoadManager::CloseSaveFile(BGSSaveLoadFile*, bool): closes and frees the file; true also moves it to its final
    // name. 0xCECD40, 0xB77680, 0xBF8BF0, 0xBF8F80.
    inline constexpr REL::VariantID CloseSaveFile{ 571227, 2228032 };
    // BGSSaveLoadManager::DeleteSaveFile(const char*, int, bool); F4SE replaces its entry and deletes the co-save there.
    // 0xCECF50, 0xB77870, 0xBF8DE0, 0xBF9170.
    inline constexpr REL::VariantID DeleteSaveFile{ 809711, 2228033 };
    // BGSSaveLoadManager::GetFullPath(const char*, char(&)[260], bool temporary). 0xCECB70, 0xB774B0, 0xBF8A20, 0xBF8DB0.
    inline constexpr REL::VariantID GetFullPath{ 505311, 2228030 };
    // BGSSaveLoadManager::SetMostRecentSaveGame(const char*, int). 0xCF0060, 0xB7B2C0, 0xBFD440, 0xBFD7D0.
    inline constexpr REL::VariantID SetMostRecentSaveGame{ 297422, 2228072 };
    // BGSSaveLoadManager::DoLoadGame(const char*, int, uint32, bool, bool). 0xCED6F0, 0xB78080, 0xBF95F0, 0xBF9980.
    inline constexpr REL::VariantID DoLoadGame{ 540706, 2228040 };
    // BGSSaveLoadFileEntry::IsCorrupt(). 0xCDAD50, 0xB69100, 0xBEA410, 0xBEA7A0.
    inline constexpr REL::VariantID IsCorrupt{ 1366239, 2227870 };
    // NiFile::Flush(): false when the disk did not take the whole buffer. 0x1B3ED00, 0x155ED00, 0x16790F0, 0x1679410.
    inline constexpr REL::VariantID FlushFile{ 526864, 2268568 };
    // BGSSaveLoadFile: its name without a folder at 0, its BSFile* here.
    inline constexpr std::ptrdiff_t kSaveStream = 0x108;
}
namespace RaceSwitchTints {
    // BGSCharacterTint::Entries::MakeContiguous(const Template::Groups*): OG 163 0x2A48E0, AE 221 0x3FE650, AE 240 0x3FE970.
    inline constexpr REL::VariantID MakeContiguous{ 1452043, 2196510 };
}
namespace MixedTints {
    // TESNPC::InitItemImpl(): OG 163 0x5B76B0, NG 984 0x603700, AE 221 0x6570B0, AE 240 0x6573D0.
    inline constexpr REL::VariantID InitItemImpl{ 561320, 2207446 };
    // TESRace::GetTintingTemplateEntryByID(id): OG 163 0x604140, NG 984 0x6390C0, AE 221 0x68CA60, AE 240 0x68CD80.
    inline constexpr REL::VariantID GetTintingTemplateEntryByID{ 420022, 2208167 };
    // Its only call in InitItemImpl (capstone 163/984/221/240).
    inline constexpr std::ptrdiff_t kFindCallOffsetOg = 0x7E9;
    inline constexpr std::ptrdiff_t kFindCallOffsetAe = 0x761;
}
namespace MissingMasters {
    // TESDataHandler::CompileFiles(bool): OG 163 0x116C20, NG 984 0x294110, AE 221 0x2E7D00, AE 240 0x2E8020.
    inline constexpr REL::VariantID CompileFiles{ 57137, 2192321 };
    // Its only two callers. Main::InitTES: 0xD379E0, 0xBAC850, 0xC32060, 0xC323F0. Main::PerformGameReset: 0xD3B800, 0xBB1350,
    // 0xC36BA0, 0xC36F30. Offsets of the calls: OG, NG, both AE.
    inline constexpr REL::VariantID InitTES{ 708657, 2228911 };
    inline constexpr std::array<std::ptrdiff_t, 3> kInitTESCall{ 0x2EF, 0x2F4, 0x2F9 };
    inline constexpr REL::VariantID PerformGameReset{ 124452, 2228946 };
    inline constexpr std::array<std::ptrdiff_t, 3> kResetCall{ 0x5A9, 0x27D, 0x2A1 };
    // PluginsFile::WriteOut(const BSTArray<TESFile*>&): 0x46330, 0x1F87C0, 0x24CE90, 0x24D1B0.
    inline constexpr REL::VariantID WriteOut{ 420121, 2189106 };
    // PluginsFile::CollectFiles(BSTArray<BSFixedString>&, bool onlySwitchedOn): 0x46610, 0x1F8D70, 0x24D440, 0x24D760. Called, not hooked.
    inline constexpr REL::VariantID CollectFiles{ 33174, 2189108 };
    // Actor::InitItemImpl: 0xDADAE0, 0xC14950, 0xC9A590, 0xC9A920.
    inline constexpr REL::VariantID ActorInitItem{ 643034, 2230233 };
}
namespace CollisionMarkerOverlap {
    // vtable slot 0x85 (addrlib on 1.10.163 / 1.11.221 / 1.11.240): TESObjectREFR::InitHavok OG 0x402680,
    // AE 0x50A120; Actor::InitHavok OG 0xD76000, AE 0xC5F600. docs/fixes/collision-marker-overlap.md.
    inline constexpr REL::VariantID RefrInitHavok{ 1576827, 2201042 };
    inline constexpr REL::VariantID ActorInitHavok{ 1338178, 2229704 };
}
// Missing, damaged and foreign files, src/fixes/BrokenFiles.cpp: bytes and call targets read on 1.10.163, 1.10.984, 1.11.221 and
// 1.11.240 (docs/fixes/broken-files.md has the addresses).
namespace BrokenFiles {
    // NiObject::Clone(NiCloningProcess&).
    inline constexpr REL::VariantID CloneWithProcess{ 418201, 2269855 };
    // The functions that ask for a model and copy the answer unseen, with those two calls.
    struct ModelCalls {
        std::ptrdiff_t demand;
        std::ptrdiff_t clone;
    };
    // BSTempEffectDebris's constructor: shell casings and the debris of destroyed objects.
    inline constexpr REL::VariantID TempEffectDebris{ 1075623, 2212059 };
    inline constexpr ModelCalls kDebrisOg{ 0x70, 0x11B }, kDebrisAe{ 0x71, 0x128 };
    // TESObjectREFR::AddAddonNodes, the light of an add-on node.
    inline constexpr REL::VariantID AddAddonNodes{ 1019425, 2200840 };
    inline constexpr ModelCalls kAddonLightOg{ 0x240, 0x249 }, kAddonLightAe{ 0x246, 0x24F };
    // BookMenu::LoadBook.
    inline constexpr REL::VariantID LoadBook{ 690599, 2248517 };
    inline constexpr ModelCalls kBookOg{ 0x73, 0x7C }, kBookAe{ 0x6F, 0x78 };
    // NiStream::LoadFixedString(BSFixedString&).
    inline constexpr REL::VariantID LoadFixedString{ 1374106, 2270583 };
    // BSMaterialDB::DBTraits::Create's one call of BSShaderData::LoadBinary, and DBTraits::Destroy(BSShaderData*&).
    inline constexpr std::ptrdiff_t kLoadBinaryCallOg = 0x1C8, kLoadBinaryCallAe = 0x1C0;
    inline constexpr REL::VariantID DestroyMaterial{ 1169751, 2274955 };
    // BSMaterialDB::Demand that answers with the database entry; every other way to a material goes through it.
    inline constexpr REL::VariantID DemandMaterialEntry{ 676316, 2274962 };
    // Sky::UpdateSound: the random number divided by thunder sounds * lightning frequency.
    inline constexpr REL::VariantID UpdateSkySound{ 361549, 2208852 };
    inline constexpr std::ptrdiff_t kThunderChanceOg = 0x403, kThunderChanceAe = 0x365;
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
namespace StreamerCache {
    // The BSSystemFileStreamer::Streamer itself (OG 163 0x5BE7DE0, NG 984 0x3171250, AE 240 0x3422150), same layout on all.
    inline constexpr REL::VariantID Streamer{ 1031271, 2703288 };
    inline constexpr std::ptrdiff_t kServed = 0x1A8;
    inline constexpr std::ptrdiff_t kMissed = 0x1B0;
    inline constexpr std::ptrdiff_t kEntries = 0x1F0;
    inline constexpr std::ptrdiff_t kNextNew = 0x200;
    inline constexpr std::ptrdiff_t kEnd = 0x208;
    inline constexpr std::size_t kEntrySize = 0x60;
}
namespace MeshMemory {
    // BSD3DResourceCreator's BufferAllocator*, and its eight D3DBufferHeaps: same offsets on 163 / 984 / 221 / 240.
    inline constexpr std::ptrdiff_t kAllocator = 0x99120;
    inline constexpr std::size_t kPieceSize = 0x130;
    inline constexpr std::ptrdiff_t kUsed = 0x12C;
}
namespace PluginPages {
    // The value of uESMPageCacheMaxPageCount:General; the setting's name pointer follows at +8. Only Main::StartUp and
    // Main::PerformGameReset read it. OG 163 0x378E9C0, NG 984 0x2CC0F90, AE 221 0x2F27570, AE 240 0x2F32560.
    inline constexpr REL::VariantID MaxPageCount{ 189229, 189229 };
    // The TESPageCache in use, null between two of them. OG 163 0x58D3360, NG 984 0x2E68E40, AE 221 0x30E0300, AE 240 0x30EB380.
    inline constexpr REL::VariantID Current{ 245093, 2689140, 4796427 };
    // BSFile::PageCache, 0xD0 bytes on all four.
    inline constexpr std::ptrdiff_t kPageCount = 0x70;
    inline constexpr std::ptrdiff_t kReadStates = 0xC8;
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
namespace RipePlants {
    // OG 163 / NG 984 / AE 221 / AE 240 for every address here, read from the four executables.
    // TESProduceForm::SetHarvested(TESObjectREFR*, bool): 0x162870 / 0x2c8780 / 0x31cb50 / 0x31ce70.
    inline constexpr REL::VariantID SetHarvested{ 1177, 2193332 };
    // TESObjectCELL::HandleExpiredReferences: 0x3bbb30 / 0x47e3d0 / 0x4d2250 / 0x4d2570. Fusion World hooks its entry.
    inline constexpr REL::VariantID HandleExpiredReferences{ 1080467, 2200352 };
    // TESForm::SetEmpty(bool): 0x1540d0 / 0x2be710 / 0x312b20 / 0x312e40.
    inline constexpr REL::VariantID SetEmpty{ 548496, 2193130 };
    // The one `call rel32` to SetEmpty in each of the two; the first is at the same offset on all four.
    inline constexpr std::ptrdiff_t kScriptCallOffset = 0x44;
    inline constexpr std::ptrdiff_t kResetCallOffsetOg = 0x5E9, kResetCallOffsetNg = 0x64B, kResetCallOffsetAe = 0x644;
}
namespace WornEffects {
    // OG 163 / NG 984 / AE 221 / AE 240 for every address here, read from the four executables.
    // Actor::CastPermanentMagic(bool, bool): 0xe12980 / 0xc59f90 / 0xcdfbd0 / 0xcdff60.
    inline constexpr REL::VariantID CastPermanentMagic{ 64341, 2231287 };
    // Actor::DispelPermanentMagic(bool, bool, bool, bool worn, bool now): 0xe12c50 / 0xc5a280 / 0xcdfec0 / 0xce0250.
    inline constexpr REL::VariantID DispelPermanentMagic{ 821197, 2231288 };
    // ContainerMenu::ToggleItemEquipped: 0x1265f40 / 0xfb9500 / 0x103f1d0 / 0x103f560, and its one call to
    // DispelPermanentMagic, at the same offset on all four.
    inline constexpr REL::VariantID ToggleItemEquipped{ 1085355, 2248618 };
    inline constexpr std::ptrdiff_t kDispelCallOffset = 0x16B;
    // bool Actor::CanCastWornEnchantment(EnchantmentItem*): 0xe12560 / 0xc59900 / 0xcdf540 / 0xcdf8d0.
    inline constexpr REL::VariantID CanCastWornEnchantment{ 1169679, 2231283 };
    // void MagicCaster::CastWornEnchantment(MagicItem*, TESBoundObject* item, bool loadCast):
    // 0xc63450 / 0xb0eb10 / 0xb82530 / 0xb824b0.
    inline constexpr REL::VariantID CastWornEnchantment{ 670784, 2226291 };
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
namespace CrashGuards {
    // NiObject::CreateClone returns its own object; bhkNPCollisionProxyObject inherits it.
    inline constexpr REL::VariantID NiObjectCreateClone{ 6533, 2269847 };
    inline constexpr REL::VariantID HandIkControlsModify{ 1396369, 2284321 };  // hkbHandIkControlsModifier::modifyInternal
    inline constexpr REL::VariantID TraversePath{ 628689, 2269662 };  // lists the loose files under a folder
    inline constexpr REL::VariantID GetCurrentFurniture{ 1428702, 2232400 };  // AIProcess
    // Actor::SetAnimationGraphManagerImpl calls both on a loading thread.
    inline constexpr REL::VariantID AddActorWeaponsToTargetKeywords{ 9003, 2232588 };  // MiddleHighUtil
    inline constexpr REL::VariantID SetAnimationGraphManager{ 1535818, 2232317 };  // AIProcess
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
namespace MaterialRelease {
    // BSMaterialManager::UnregisterMaterial: OG 163 0x285ffa0, NG 984 0x20a4d20, AE 221 0x21fa490, AE 240 0x2201ec0.
    inline constexpr REL::VariantID UnregisterMaterial{ 1393394, 2318459 };
    // Whether the table of shared materials is in use, and what stands in the slot of a removed one.
    inline constexpr REL::VariantID TableActive{ 1347787, 2712958 };
    inline constexpr REL::VariantID RemovedSlot{ 110705, 2678008, 4784676 };
}
namespace TextureUploadWait {
    // BSGraphics::WaitTextureUntilReady: OG 163 0x1d09930, NG 984 0x16fa960, AE 221 0x1815730, AE 240 0x1815c00. One call
    // on each, at the end of BSGraphics::LoadTextureData.
    inline constexpr REL::VariantID WaitTextureUntilReady{ 1057917, 2276806 };
}
namespace TextureRequests {
    // BSTextureStreamer::Manager::Request: OG 163 0x1cb9760, NG 984 0x16b28b0, AE 221 0x17cd650, AE 240 0x17cdb00.
    inline constexpr REL::VariantID Request{ 995300, 2275564 };
    // Next on the manager's list of free requests: OG 163 0x1cb8210, NG 984 0x16b1230, AE 221 0x17cbfd0, AE 240 0x17cc530.
    inline constexpr REL::VariantID NextFree{ 113318, 2275554 };
    // BSTextureStreamer::TextureRequest::TextureRequest(bool): OG 163 0x1cb2b80, NG 984 0x16add30, AE 221 0x17c8ad0, AE 240 0x17c91e0.
    inline constexpr REL::VariantID Construct{ 28579, 2275507 };
    // In Request, the same on all four: the second try after a wait, `lea rcx, [manager + list]; call NextFree`, and the first
    // instruction that names a field of the request (OG its handle, later the link 0x10 before it).
    inline constexpr std::ptrdiff_t kListLoad = 0x63, kRetryCall = 0x6A, kLayout = 0x82;
    // The entry's handle, with the texture after it. 1.11.240 has 8 more bytes before them than 163, 984 and 221.
    inline constexpr std::uint8_t kHandle = 0xC0, kHandle240 = 0xC8;
    inline constexpr std::size_t kSizeAfterHandle = 0x50;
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
    // BSResource::RegisterArchiveMemoryCacheList(const char*): the archives Register reads whole into memory. Called once, by
    // Main::StartUp: OG 163 0x1b6f410, NG 984 0x1581000, AE 240 0x169be00.
    inline constexpr REL::VariantID RegisterMemoryCacheList{ 104471, 2269263 };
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
namespace PeopleCrashes {
    // The code that builds the cloth of the hair for BSFaceGenUtils::AttachHeadHelper: OG 163 0x6907f0 (its own function),
    // NG 984 0x69d800, AE 221 0x6f0fd0, AE 240 0x6f12e0 (inside AttachHeadHelper). Offsets: the call to CreateClothFor3d.
    inline constexpr REL::VariantID AttachHeadCloth{ 288620, 2209556 };
    inline constexpr std::ptrdiff_t kHeadClothCallOg = 0x62;
    inline constexpr std::ptrdiff_t kHeadClothCallNg = 0x160;
    // Behind Actor.Kill and Actor.KillSilent: OG 163 0x13899a0, NG 984 0x1082e00, AE 221 0x11089e0, AE 240 0x1108d30.
    inline constexpr REL::VariantID KillHelper{ 113828, 2251955 };
    // OG 163 0x9d3590, NG 984 0x93f320, AE 221 0x992ab0, AE 240 0x992dc0.
    inline constexpr REL::VariantID GetPowerArmorConditionProtectedByArmor{ 294836, 2219523 };
    // BGSBodyPartData::GetBodyPart: OG 163 0x55f620, 0x55f600; AE 240 0x617b60, 0x617b40.
    inline constexpr REL::VariantID GetBodyPartByValue{ 1521196, 2206216 };
    inline constexpr REL::VariantID GetBodyPartByLimb{ 643681, 2206215 };
    // Projectile::ProcessImpacts: OG 163 0xfcc660, NG 984 0xdbe800, AE 221 0xe445a0, AE 240 0xe44930.
    inline constexpr REL::VariantID ProcessImpacts{ 1011918, 2236980 };
    // MagicItem::GetAVEffect: OG 163 0x78040, NG 984 0x217510, AE 221 0x26b820, AE 240 0x26bb40.
    inline constexpr REL::VariantID GetAVEffect{ 959596, 2189832 };
}
namespace Player {
    inline constexpr REL::VariantID SetLevel{ 1165377, 2232966 };
    // void ProcessLists::StopCombatandAlarmonActor(Actor*, bool dontEndAlarm)
    inline constexpr REL::VariantID StopCombatAndAlarmOnActor{ 676054, 2234049 };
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
    // ActorEquipManager::EquipSpell / UnequipSpell(Actor*, SpellItem*, const BGSEquipSlot*). The EquipSpell taking a
    // casting source calls this one.
    inline constexpr REL::VariantID EquipSpell{ 867284, 2231393 };
    inline constexpr REL::VariantID UnequipSpell{ 919397, 2231396 };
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
namespace Papyrus {
// BSScript::NF_util::NativeFunctionBase::CanBeCalledFromTasklets(), the same entry in the table of every native function class
// of the game.
inline constexpr REL::VariantID CanBeCalledFromTasklets{ 1275642, 2314778 };
}
namespace Input {
// BSPCGamepadDeviceHandler::FindConnectedGamepadID(), and the controller it has (-1: none).
inline constexpr REL::VariantID FindConnectedGamepad{ 345528, 2268502 };
inline constexpr std::ptrdiff_t kDeviceId = 0xC;
// ProcessWinPCRawInput(const RAWINPUT*) and Poll(float) of BSPCKeyboardDevice and BSPCMouseDevice. Both keep the keys as
// of the last poll at the same place, a byte for each key and a bit for each button.
inline constexpr REL::VariantID KeyboardReport{ 789103, 2268457 };
inline constexpr REL::VariantID KeyboardPoll{ 191391, 2268454 };
inline constexpr REL::VariantID MouseReport{ 42661, 2268463 };
inline constexpr REL::VariantID MousePoll{ 588810, 2268460 };
inline constexpr std::ptrdiff_t kPolledKeys = 0x70;
inline constexpr std::ptrdiff_t kKeysDown = 0x170;
inline constexpr std::ptrdiff_t kButtonsDown = 0x71;
}
namespace FreezeReporter {
    // BSSystemMonitor's timers, 0x18 bytes each: a performance counter value first. Main::Run starts timer 0 in every round, also
    // while the window is inactive; Renderer::End starts timer 1 after every picture, the loading screen's too. StartTimer (OG
    // 0x2926D80, NG 0x2152180, 1.11.221 0x22A7860, 1.11.240 0x22AF290) and its callers read in all four.
    inline constexpr REL::VariantID Timers{ 40823, 2713402 };
    inline constexpr std::ptrdiff_t kPictureTimer = 0x18;
    // `mov rdi, rcx` in the engine's three lock functions: from there the lock's address stays in RDI for the whole wait.
    inline constexpr std::ptrdiff_t kLockReadToRdi = 0x6;
    inline constexpr std::ptrdiff_t kLockWriteToRdi = 0xA;
    inline constexpr std::ptrdiff_t kSpinLockToRdi = 0xA;
}
namespace PluginLists {
// TESFileArray::GetOrCreate(TESFile* const*, uint32), TESFileArray::Add(TESFile*) const: the shared list of the plugins that
// have a record, and the same list with one more. All is the array of all lists.
inline constexpr REL::VariantID GetOrCreate{ 687524, 2193047 };
inline constexpr REL::VariantID Add{ 517502, 2193036 };
inline constexpr REL::VariantID All{ 908576, 2689170, 4796457 };
}
namespace RecordParts {
// FormComponentCollection::InitFormComponentArray(TESForm*) and TESForm::GetFormComponent(uint32 type).
inline constexpr REL::VariantID InitFormComponentArray{ 1548994, 2192862 };
inline constexpr REL::VariantID GetFormComponent{ 331224, 2193155 };
}
namespace CellSearch {
// TESFile::FindForm(TESForm*), TESFile::TESRewindChunk() and TESWorldSpace::GetOffsetData(TESFile*).
inline constexpr REL::VariantID FindForm{ 1324254, 2192521 };
inline constexpr REL::VariantID RewindChunk{ 737725, 2192526 };
inline constexpr REL::VariantID GetOffsetData{ 1384464, 2202941 };
// BSFile: whether it is open, as FindForm asks.
inline constexpr std::ptrdiff_t kFileOpen = 0x4C;
}
namespace EnableParent {
// ExtraDataList::AddEnableStateChild(const ObjectRefHandle&), ExtraDataList::InitItem(TESForm*) and what makes a reference's handle.
inline constexpr REL::VariantID AddEnableStateChild{ 1506805, 2190271 };
inline constexpr REL::VariantID InitItem{ 639449, 2190102 };
inline constexpr REL::VariantID CreateHandle{ 0, 2188676 };
}
namespace PluginName {
// LoadInStartsEnabledQuestsForFile(TESFile*), called only by ConstructObjectList, which ignores its result.
inline constexpr REL::VariantID LoadStartsEnabledQuests{ 170998, 2192454 };
}
namespace StartTimes {
// TESDataHandler::ConstructObjectList(TESFile*, bool), once for each plugin; TESDataHandler::InitAllForms();
// AnimationSystemUtils::PreloadAnimationData(), at the end of InitAllForms.
inline constexpr REL::VariantID ConstructObjectList{ 1043280, 2192326 };
inline constexpr REL::VariantID InitAllForms{ 189223, 2192344 };
inline constexpr REL::VariantID PreloadAnimationData{ 277120, 2214331 };
}
namespace StartOrder {
// BSJobs::JobList::AddJob(void (*)(void*), void*, const char*) and InsertSyncPoint(SyncType), as InitAllForms calls them.
inline constexpr REL::VariantID AddJob{ 546314, 2268875 };
inline constexpr REL::VariantID InsertSyncPoint{ 625755, 2268876 };
}
namespace QuestLoad {
// void TESQuest::SetOffsetForFile(TESFile*, uint32). TESQuest::FindInFileFast, which the search for a record in a plugin asks
// first, reads what it files.
inline constexpr REL::VariantID SetOffsetForFile{ 136318, 2207717 };
// static void TESQuest::LoadAllChildDataForAllQuests(), only called by BGSStoryTeller::LoadGame, and
// void TESQuest::LoadAllChildDataFromFile(TESFile*, BSScrapArray<TESForm*>&).
inline constexpr REL::VariantID LoadAllChildDataForAllQuests{ 1214813, 2207829 };
inline constexpr REL::VariantID LoadAllChildDataFromFile{ 520558, 2207831 };
}
namespace LoadCleanup {
// The last step of a save load (called by BGSSaveLoadManager::EndLoadGame), and where it takes a record from an entry of the
// table of all records.
inline constexpr REL::VariantID LoadGameCleanUp{ 1337074, 2228163 };
inline constexpr std::ptrdiff_t kReadOffsetOg = 0x107;
inline constexpr std::ptrdiff_t kReadOffsetAe = 0x115;
}
namespace PipboySort {
// PipboyInventoryData::SortItems(SORT_ON_FIELD), the game's sort of its entries (array, sorter, first, last) and the sorter's
// int operator()(PipboyObject*, PipboyObject*). Only these call each other.
inline constexpr REL::VariantID SortItems{ 1292464, 2225244 };
inline constexpr REL::VariantID Sort{ 623506, 2225289 };
inline constexpr REL::ID PartitionOg{ 371035 };
inline constexpr REL::VariantID Compare{ 105424, 2225349 };
}
namespace LongEffects {
// The last four bytes of an ActiveEffect, which the game leaves alone.
inline constexpr std::ptrdiff_t kUnused = 0x94;
}
namespace FurnitureTiming {
// BGSProcedureSandboxExecState::ScanWorld: a person looks for something to do. BGSAnimationSubGraphDataSingleton::
// RetrieveSubGraphDataHelper(race, id): the search through a race's animation sets.
inline constexpr REL::VariantID ScanWorld{ 8222, 2211233 };
inline constexpr REL::VariantID FindAnimationSet{ 584453, 2188868 };
}
namespace Sound {
// BSAudioManagerThread: what it sleeps between two rounds.
inline constexpr std::ptrdiff_t kThreadSleepMs = 0x64;
}
// The bytes of both were compared on 1.10.163, 1.10.984, 1.11.221 and 1.11.240.
namespace EngineErrors {
// BSLightingShader::SetupGeometry (163 0x289DD10, 984 0x20DE120, 221 0x2233810, 240 0x223B240) and where it limits the smoothness
// of a forward pass.
inline constexpr REL::VariantID LightingSetupGeometry{ 1163207, 2318996 };
inline constexpr std::ptrdiff_t kShineOg = 0x313;
inline constexpr std::ptrdiff_t kShineAe = 0x5FB;
// The comparison BSBatchRenderer::SortGroupingAlphaGroups hands to qsort: 163 0x2882280, 984 0x20C5670, 221 0x221ADE0, 240 0x2222810.
inline constexpr REL::VariantID CompareLayers{ 333047, 2318735 };
inline constexpr std::ptrdiff_t kLayerDepth = 0x18;
// PlayerCharacter::UpdateTopicInfoSayOnce (163 0xEB82A0, 984 0xCEF6A0, 221 0xD75350, 240 0xD756E0), the lock it takes, and
// UpdateRepeatableSpeechChallengeTopicInfo (163 0xEB86D0, 984 0xCEFA70, 221 0xD75720, 240 0xD75AB0), which takes none.
inline constexpr REL::VariantID UpdateSayOnce{ 726645, 2233177 };
inline constexpr REL::VariantID SayOnceLock{ 251267, 2698641 };
inline constexpr REL::VariantID UpdateSpeechRepeat{ 59684, 2233179 };
}
namespace JobThreads {
// JobListManager::ServingThread::ThreadProc: 163 0xCC0720, 984 0xB57AE0, 221 0xBD70A0, 240 0xBD7430. RunJobLists is no place to hook:
// NG and AE inline it here and never call the copy with its own id.
inline constexpr REL::VariantID ServingThreadProc{ 1166392, 2227631 };
// TESQuest::AddQuestUpdateJob(TESQuest*, BSJobs::JobList*), one caller: 163 0x5D7B20, 984 0x6182A0, 221 0x66BC50, 240 0x66BF70.
inline constexpr REL::VariantID AddQuestUpdateJob{ 1015399, 2207751 };
}
// The main thread's three waits for loading. Checked on 1.10.163, 1.10.984, 1.11.221 and 1.11.240.
namespace LoadingWait {
// bool BSJobs::JobList::TryWait(): 163 0x1b50540, 984 0x156dd90, 221 0x16881a0, 240 0x16884c0.
inline constexpr REL::VariantID TryWait{ 1143753, 2268880 };
// PositionPlayerJob (console travel, doors, fast travel, new game) and LoadGameJob: each one's list and its job.
inline constexpr REL::VariantID PlacePlayerList{ 37289, 2698078 };
inline constexpr REL::VariantID PlacePlayerJob{ 222694, 2228997 };
inline constexpr REL::VariantID LoadSaveList{ 276364, 2697809 };
inline constexpr REL::VariantID LoadSaveJob{ 646554, 2228109 };
// InitGameDataThread::WaitFinished: 163 0xd53d10, 984 0xbbc4c0, 221 0xc420e0, 240 0xc42470. Two places in its loop, and the
// thread's event for being done.
inline constexpr REL::VariantID WaitForData{ 377973, 2229119 };
inline constexpr std::ptrdiff_t kAskThread = 0x14;
inline constexpr std::ptrdiff_t kSleepZero = 0x28;
inline constexpr std::ptrdiff_t kDataThreadDone = 0x50;
}
namespace Weather {
// bool TESObjectLAND::GetLandHeight(const NiPoint3&, float&).
inline constexpr REL::VariantID GetLandHeight{ 174422, 2200056 };
}
namespace LightLOD {
// DrawWorld::pCamera, the camera the world is drawn with, and whether TAA jitters it.
inline constexpr REL::VariantID WorldCamera{ 1444212, 2712877 };
inline constexpr REL::VariantID EnableTAA{ 460417, 2704658 };
}
namespace WorldCrashes {
// Arrays run {1.10.163, 1.10.984, 1.11.221 and 1.11.240}; an offset of 0 means that build does not have the place.
using Offsets = std::array<std::ptrdiff_t, 3>;
// TESObjectREFR::Load, where it stores the base object it looked up.
inline constexpr REL::VariantID LoadReference{ 962336, 2200726 };
inline constexpr Offsets kStoreBase{ 0x556, 0x568, 0x561 };
// Reads of a reference's base object without a test, and where each goes when the object is not of the kind it looks for.
struct BaseRead {
    REL::VariantID function;
    Offsets load;
    std::array<std::uint8_t, 7> bytes;
    Offsets skip;
};
inline constexpr std::array<BaseRead, 6> kBaseReads{ {
    // TESObjectREFR::CanBeMoved; EnsureStartingPosition has a copy of it from 1.10.984 on.
    { REL::VariantID{ 683719, 2200898 }, { 0x1C, 0x1C, 0x15 }, { 0x48, 0x8B, 0x83, 0xE0, 0x00, 0x00, 0x00 }, { 0x4D, 0x71, 0x6A } },
    { REL::VariantID{ 1042536, 2200897 }, { 0, 0x1C, 0x15 }, { 0x48, 0x8B, 0x86, 0xE0, 0x00, 0x00, 0x00 }, { 0, 0x71, 0x6A } },
    // TESObjectCELL::BuildTeleportDoorList, FindTeleportDoorsForLocation
    { REL::VariantID{ 755119, 2200340 }, { 0x8F, 0x8F, 0x8F }, { 0x48, 0x8B, 0x86, 0xE0, 0x00, 0x00, 0x00 }, { 0xEE, 0xEE, 0xEE } },
    { REL::VariantID{ 209268, 2200341 }, { 0x9B, 0x91, 0x91 }, { 0x48, 0x8B, 0x85, 0xE0, 0x00, 0x00, 0x00 }, { 0x10A, 0x100, 0x100 } },
    // TESObjectREFR::GetVoiceType, LoadGame
    { REL::VariantID{ 1122918, 2200741 }, { 0x2B, 0x2B, 0x2B }, { 0x48, 0x8B, 0x8B, 0xE0, 0x00, 0x00, 0x00 }, { 0x41, 0x41, 0x41 } },
    { REL::VariantID{ 996018, 2200755 }, { 0x18F, 0x188, 0x188 }, { 0x48, 0x8B, 0x8E, 0xE0, 0x00, 0x00, 0x00 }, { 0x1C7, 0x1C0, 0x1C0 } },
} };
// Main::StartOfFrameUpdate, Main::OnIdle and what their check of the player's outdoor cell calls.
inline constexpr REL::VariantID StartOfFrameUpdate{ 826184, 2228948 };
inline constexpr REL::VariantID OnIdle{ 633524, 2228917 };
inline constexpr REL::VariantID IsPointInCellExterior{ 1551575, 2200363 };
inline constexpr REL::VariantID UpdateCurrentGridCell{ 500156, 2192024 };
// The check's second read of the old cell's world: test byte [rbx+0x40], 1; jne; mov <world>, [rbx+0xC8].
inline constexpr std::array<std::uint8_t, 13> kReadWorldFrame{ 0xF6, 0x43, 0x40, 0x01, 0x75, 0x07, 0x48, 0x8B, 0xBB, 0xC8, 0x00, 0x00, 0x00 };
inline constexpr std::array<std::uint8_t, 16> kReadWorldIdle{ 0xF6, 0x43, 0x40, 0x01, 0x4C, 0x8B, 0xCE, 0x75, 0x07, 0x4C, 0x8B, 0x8B, 0xC8, 0x00, 0x00, 0x00 };
// TES: a move of the loaded area waits for the next frame (bool), and where to (NiPoint3).
inline constexpr REL::VariantID AreaMoveQueued{ 1431426, 2689036, 4796322 };
inline constexpr REL::VariantID QueuedAreaPosition{ 1113200, 2689044, 4796330 };
inline constexpr REL::VariantID ReturnToLastKnownGoodPosition{ 441922, 2232943 };  // PlayerCharacter
inline constexpr REL::VariantID AddReference{ 128520, 2200618 };  // TESObjectCELL
inline constexpr std::array<std::uint8_t, 10> kAddReferenceEntry{ 0x44, 0x88, 0x44, 0x24, 0x18, 0x48, 0x89, 0x54, 0x24, 0x10 };
// GetSaveLocationFormForRef(TESObjectREFR*), called only by BGSSaveLoadInitialData::SaveInitialData:
// 1.10.163 0xCEBF80, 1.10.984 0xB769F0, 1.11.221 0xBF7F60, 1.11.240 0xBF82F0.
inline constexpr REL::VariantID SaveLocationForm{ 563500, 2228018 };
inline constexpr std::array<std::uint8_t, 14> kSaveLocationFormEntry{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x85, 0xC9, 0x74, 0x35 };
// TESObjectREFR::ProcessInWater, its call of TESObjectCELL::GetbhkWorld; PlayerCharacter::ProcessInWater;
// BGSWaterCollisionManager::ApplyCurrent (waterfalls).
inline constexpr REL::VariantID ProcessInWater{ 180402, 2201190 };
inline constexpr Offsets kInWaterWorldCall{ 0x27, 0x28, 0x28 };
inline constexpr REL::VariantID PlayerProcessInWater{ 695975, 2232900 };
inline constexpr std::array<std::uint8_t, 10> kPlayerInWaterEntryOg{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x18 };
inline constexpr std::array<std::uint8_t, 10> kPlayerInWaterEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10 };
inline constexpr REL::VariantID ApplyCurrent{ 1244158, 2213884 };
inline constexpr std::array<std::uint8_t, 11> kApplyCurrentEntryOg{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x10, 0x44, 0x89, 0x40, 0x18 };
inline constexpr std::array<std::uint8_t, 11> kApplyCurrentEntryAe{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x58, 0x10, 0x4C, 0x89, 0x48, 0x20 };
// TESQuest::ClearAliases, its load of promoteTask (+0x3D) and its call of IOManager::CancelTask (+0x56).
inline constexpr REL::VariantID ClearAliases{ 437508, 2207787 };
inline constexpr std::array<std::uint8_t, 12> kClearAliasesEntry{ 0x48, 0x8B, 0xC4, 0x57, 0x48, 0x83, 0xEC, 0x60, 0x48, 0x89, 0x58, 0x18 };
inline constexpr std::array<std::uint8_t, 7> kLoadPromoteTask{ 0x48, 0x8B, 0x96, 0xD0, 0x02, 0x00, 0x00 };
inline constexpr REL::VariantID CancelTask{ 768217, 2275037 };
inline constexpr REL::VariantID IOManager{ 510460, 2704140 };
// Where the destruction of a reference's handle clears the handle bits: BSPointerHandleManagerInterface::Destroy (three
// kinds of reference on 1.10.163) and, from 1.10.984 on, its many inlined copies.
struct HandleClear {
    REL::VariantID function;
    Offsets offset;
};
inline constexpr std::array<HandleClear, 21> kHandleClears{ {
    { REL::VariantID{ 290360, 2192436 }, { 0x63, 0x5B, 0x5B } },
    { REL::VariantID{ 795578, 2207977 }, { 0x60, 0x54, 0x54 } },
    { REL::VariantID{ 1105595, 0 }, { 0x60, 0, 0 } },
    { REL::VariantID{ 217925, 0 }, { 0x60, 0, 0 } },
    { REL::VariantID{ 0, 2192270 }, { 0, 0x124, 0x124 } },
    { REL::VariantID{ 0, 2193921 }, { 0, 0x453, 0x453 } },
    { REL::VariantID{ 0, 2194607 }, { 0, 0x32, 0x32 } },
    { REL::VariantID{ 0, 2199154 }, { 0, 0x3BC, 0x3BC } },
    { REL::VariantID{ 0, 2200617 }, { 0, 0x20E, 0x20E } },
    { REL::VariantID{ 0, 2204591 }, { 0, 0x474, 0x474 } },
    { REL::VariantID{ 0, 2206544 }, { 0, 0x7E, 0x7E } },
    { REL::VariantID{ 0, 2207833 }, { 0, 0xAE2, 0xAE2 } },
    { REL::VariantID{ 0, 2209322 }, { 0, 0x373, 0x373 } },
    { REL::VariantID{ 0, 2222691 }, { 0, 0x58, 0x58 } },
    { REL::VariantID{ 0, 2225003 }, { 0, 0x14CE, 0x14EB } },
    { REL::VariantID{ 0, 2228212 }, { 0, 0x1D1, 0x1D1 } },
    { REL::VariantID{ 0, 2231703 }, { 0, 0x1AA, 0x1AA } },
    { REL::VariantID{ 0, 2232057 }, { 0, 0x172, 0x172 } },
    { REL::VariantID{ 0, 2232884 }, { 0, 0x712, 0x712 } },
    { REL::VariantID{ 0, 2236637 }, { 0, 0xA1, 0xA1 } },
    { REL::VariantID{ 0, 2236793 }, { 0, 0x94, 0x94 } },
} };
}
namespace DrawPackets {
// BSLightingShaderProperty::MakeValidForRendering(BSGeometry*): OG 0x27CCB70, NG 0x201C250, 221 0x21719C0, 240 0x21793F0.
inline constexpr REL::VariantID MakeLightingValid{ 226872, 2316421 };
inline constexpr std::array<std::uint8_t, 10> kMakeLightingValid{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18 };
// BSEffectShaderProperty::SetupGeometry(BSGeometry*): OG 0x27CAB60, NG 0x201A3D0, 221 0x216FB40, 240 0x2177570.
inline constexpr REL::VariantID SetupEffectGeometry{ 1409621, 2316385 };
inline constexpr std::array<std::uint8_t, 10> kSetupEffectGeometryOg{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18 };
inline constexpr std::array<std::uint8_t, 10> kSetupEffectGeometryAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x10 };
// BSGeometry::SetSkinInstance(BSSkin::Instance*): OG 0x1BB14C0, NG 0x15BA9C0, 221 0x16D5670, 240 0x16D5A70.
inline constexpr REL::VariantID SetSkinInstance{ 457872, 2270413 };
inline constexpr std::array<std::uint8_t, 16> kSetSkinInstance{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x89, 0x40, 0x01, 0x00, 0x00 };
// BSBatchRenderer::RegisterPassGeometryGroup(BSRenderPass*, group, bool): OG 0x28809B0, NG 0x20C3CD0, 221 0x2219440, 240 0x2220E70.
inline constexpr REL::VariantID RegisterPassGeometryGroup{ 197098, 2318719 };
inline constexpr std::array<std::uint8_t, 15> kRegisterPassOg{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x44, 0x88, 0x4C, 0x24, 0x20 };
inline constexpr std::array<std::uint8_t, 15> kRegisterPassAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x44, 0x88, 0x4C, 0x24, 0x20, 0x55, 0x56, 0x57, 0x41, 0x54 };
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
// Inventory3DManager::UnloadInventoryItem: cancels the load in flight, or animates the shown model out.
inline constexpr REL::VariantID Unload{ 524897, 2249089 };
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
namespace MissingPathData {
// BSPathingRequest::Write(BSPathingStreamWrite*), BSPathBuilder::FindEntryPoint / FindExitPoint(place, place, result&) and
// BSPathingLocation's two questions. Same bodies on 1.10.163, 1.10.984, 1.11.221 and 1.11.240.
inline constexpr REL::VariantID PathingRequestWrite{ 171896, 2301157 };
inline constexpr REL::VariantID FindEntryPoint{ 175803, 2302472 };
inline constexpr REL::VariantID FindExitPoint{ 1302168, 2302473 };
inline constexpr REL::VariantID GetBestNavMeshInfo{ 914517, 2300645 };
inline constexpr REL::VariantID ResolveNavMeshInfoOnly{ 124266, 2300659 };
// The navmeshes an obstacle touches (NiPointer<BSNavmeshObstacleData>&, BSScrapArray<NiPointer<NavMesh>>&).
inline constexpr REL::VariantID GetNavMeshListForObstacle{ 109049, 2212532 };
}
namespace PowerGridItems {
// Every call of TESForm::GetFormByNumericID in the workshop and power grid code whose answer is used as a placed object
// without a look at its kind. All of them take "nothing" for an answer. The second list holds on 1.10.984 and 1.11.x.
struct LookupSite {
    std::uint64_t function;
    std::ptrdiff_t offset;
};
inline constexpr std::array<LookupSite, 47> kLookupsOg{ {
    { 1456203, 0x105 }, { 1456203, 0x213 }, { 1456203, 0x21D }, { 523652, 0x1E4 }, { 523652, 0x232 },
    { 800489, 0x102 }, { 958345, 0x162 }, { 958345, 0x177 }, { 129789, 0xC }, { 1218581, 0xF }, { 33183, 0x14 },
    { 112998, 0xB }, { 724885, 0xF }, { 1509060, 0x8 }, { 1415292, 0x8 }, { 617603, 0x10 }, { 151390, 0xB },
    { 389648, 0x26 }, { 304789, 0x88 }, { 692371, 0x186 }, { 692371, 0x192 }, { 294604, 0x17 }, { 1331135, 0x10 },
    { 288976, 0x95 }, { 700885, 0x70 }, { 952698, 0x70 }, { 1099610, 0x79 }, { 1524720, 0x62 }, { 899301, 0x62 },
    { 274048, 0x62 }, { 1231127, 0x62 }, { 605860, 0x82 }, { 325960, 0x62 }, { 1282957, 0x62 }, { 658021, 0x62 },
    { 210259, 0x8 }, { 642290, 0xB }, { 549051, 0xB }, { 883758, 0x23 }, { 883758, 0x2D }, { 883758, 0x128 },
    { 883758, 0x140 }, { 312135, 0x32 }, { 480883, 0x3E3 }, { 1315683, 0x8 },
    { 978104, 0x62 }, { 352891, 0x62 },
} };
inline constexpr std::array<LookupSite, 43> kLookupsAe{ {
    { 2194920, 0x802 }, { 2194950, 0xC3 }, { 2194997, 0x1A5 }, { 2194997, 0x317 }, { 2194997, 0x321 },
    { 2195068, 0xB2 }, { 2195070, 0x82 }, { 2195072, 0x82 }, { 2195074, 0x72 }, { 2195088, 0x122 },
    { 2195088, 0x137 }, { 2195123, 0x226 }, { 2195152, 0x1DA }, { 2195157, 0x99 }, { 2195159, 0x8A2 },
    { 2195212, 0x223 }, { 2195212, 0x233 }, { 2195213, 0x502 }, { 2195244, 0x154 }, { 2195249, 0x9B },
    { 2195263, 0x57 }, { 2195264, 0x79 }, { 2195301, 0xF8 }, { 2195301, 0x102 }, { 2195301, 0x25E },
    { 2195301, 0x292 }, { 2195475, 0xC }, { 2195475, 0x196 }, { 2195476, 0xC5 }, { 2195482, 0x19F },
    { 2195485, 0xC5 }, { 2195556, 0x1B7 }, { 2195567, 0x53 }, { 2195569, 0xC03 }, { 2195569, 0x104C },
    { 2195652, 0x284 }, { 2195668, 0x198 }, { 2195691, 0x8 }, { 2195692, 0xF }, { 2195693, 0xF }, { 2195695, 0x17 },
    { 2195696, 0xF }, { 2195697, 0x10 },
} };
// WorkshopMenu::UpdateRequirements, the wires of the selected item: 1.10.984, then 1.11.x.
inline constexpr std::array<LookupSite, 2> kMenuLookupsNg{ { { 2225003, 0x372 }, { 2225003, 0x474 } } };
inline constexpr std::array<LookupSite, 2> kMenuLookupsAe{ { { 2225003, 0x362 }, { 2225003, 0x464 } } };
}
namespace HandlePool {
// The reference handles: 0x200000 entries of 16 bytes (next free / age / in-use word, object), as CreateHandle
// (224532 / 2188375) reads them. OG: the entries themselves. NG and AE: a pointer to them, set in Main::StartUp, null
// again as the game closes.
// OG 0x38CD030, NG 0x2E63010, 1.11.221 0x30DA410, 1.11.240 0x30E5490.
inline constexpr REL::VariantID Table{ 1103816, 2688744, 4796008 };
// Its BSReadWriteLock, 8 bytes before the table on all four.
inline constexpr REL::VariantID Lock{ 884415, 2688743, 4796007 };
}

namespace Videos {
// MoviePlayer::CalculateScale(uint width, uint height, bool byWidth), CalculateXOffset(float scale, uint width, bool) and
// CalculateYOffset(float scale, uint height, bool), called once when a video opens. OG 0x2484580 / 0x24845D0 / 0x2484630,
// 1.11.240 0x1DEC720 / 0x1DEC770 / 0x1DEC7D0.
inline constexpr REL::VariantID CalculateScale{ 509142, 2300567 };
inline constexpr REL::VariantID CalculateXOffset{ 1120535, 2300568 };
inline constexpr REL::VariantID CalculateYOffset{ 588879, 2300569 };
}

namespace Limits {
// BSResource::Archive2::Manager*, its archive table at +8. OG 0x5C05FE8, NG 0x318F3E8, 1.11.221 0x3435288, 1.11.240 0x3440308.
inline constexpr REL::VariantID ArchiveManager{ 455726, 2703380 };
}

namespace AnimationSets {
// BSSubBehaviorGraphSingleton*. OG 0x5B03590, 1.11.240 0x33474B8.
inline constexpr REL::VariantID Singleton{ 992609, 2702806 };
// BSBehaviorGraphSwapSingleton::InitializeSubGraph, the only caller of Load.
// OG 0x16F3890, NG 0x1273660, 1.11.221 0x138D9D0, 1.11.240 0x138DCF0.
inline constexpr REL::VariantID Request{ 649876, 2257933 };
// BSSubBehaviorGraphSingleton::LoadSubGraph. OG 0x1710AE0, NG 0x1286090, 1.11.221 0x13A0400, 1.11.240 0x13A0720.
inline constexpr REL::VariantID Load{ 486161, 2258154 };
// BSSubBehaviorGraphSingleton::RemoveSubGraph. OG 0x1710DC0, NG 0x12862D0, 1.11.221 0x13A0640, 1.11.240 0x13A0960.
inline constexpr REL::VariantID Remove{ 99403, 2258155 };
}

namespace IniSettings {
// INISettingCollection::ReadSetting(Setting&). OG 0x1C93410, NG 0x1685970, 1.11.221 0x17A0600, 1.11.240 0x17A0A00.
inline constexpr REL::VariantID ReadSetting{ 646608, 2274839 };
}

namespace SurvivalFood {
// Papyrus Form.GetGoldValue(vm, stackID, form). OG 0x13EDF20, NG 0x10BE030, 1.11.240 0x1143F60.
inline constexpr REL::VariantID FormGetGoldValue{ 350097, 2253094 };
}

namespace BoughtDisplayItems {
// ExtraDataList::SetOwnership(TESForm* owner, bool noCrime). OG 0x86740, NG 0x2265D0, 1.11.221 0x27A8E0, 1.11.240 0x27AC00.
inline constexpr REL::VariantID SetOwnership{ 772604, 2190115 };
}

namespace TorchHand {
// ActorEquipManager::GetDesiredEquipSlot(Actor*, const BGSObjectInstance*): same body on OG, NG 1.10.984 and 1.11.240.
inline constexpr REL::VariantID GetDesiredEquipSlot{ 1207145, 2231406 };
// TESObjectREFR::SetTorchTimer(float), called by BipedAnim::AttachBipedTorch for the player only; same three versions.
inline constexpr REL::VariantID SetTorchTimer{ 188649, 2200989 };
}
}
