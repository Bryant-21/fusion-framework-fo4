#include "ItemRenderInternal.h"
#include "fusionframework/Api.h"
#include "fusionframework/DllLog.h"
#include "fusionframework/Game.h"
#include "fusionframework/PluginToml.h"
#include "fusionframework/RepairKits.h"
#include "fusionframework/Require.h"
#include "fusionframework/Translations.h"
#include "fusionframework/Travel.h"
#include "fusionframework/WorldStyle.h"
#include "FrameworkToml.h"
#include "PrecombinedInternal.h"
#include "SecondPrompt.h"
#include "ContainerNetworks.h"
#include "game/Host.h"
#include "animation/AnimationBridge.h"
#include "archives/ArchiveSettings.h"
#include "fixes/AutoCalcHealth.h"
#include "fixes/SurvivalFood.h"
#include "fixes/HiddenWeapon.h"
#include "fixes/BSFilePrefetch.h"
#include "fixes/BrokenFiles.h"
#include "fixes/CellSearch.h"
#include "fixes/ClosestLocAlias.h"
#include "fixes/CollisionMarkerOverlap.h"
#include "fixes/LegacyCellNames.h"
#include "fixes/LegacyLoadDoors.h"
#include "fixes/PlayerNameInLines.h"
#include "fixes/RaceSwitchTints.h"
#include "fixes/QuestScenes.h"
#include "fixes/SceneTopics.h"
#include "fixes/StoreHudColors.h"
#include "fixes/LegacyForceGreet.h"
#include "fixes/LegacyTerminals.h"
#include "fixes/LegacyTravelArrival.h"
#include "fixes/CombatAttackLocationFix.h"
#include "fixes/ContactSearch.h"
#include "fixes/CrashGuards.h"
#include "fixes/HandlePool.h"
#include "fixes/HavokWorkers.h"
#include "fixes/JointAngleWrap.h"
#include "fixes/EnableParentRace.h"
#include "fixes/FixSettings.h"
#include "fixes/FlightDetail.h"
#include "fixes/FreezeReporter.h"
#include "fixes/InputDevice.h"
#include "fixes/LoadingWait.h"
#include "fixes/InputPolling.h"
#include "fixes/InterfaceArchive.h"
#include "fixes/MemoryLog.h"
#include "fixes/PluginPageCache.h"
#include "fixes/FaceShapeRace.h"
#include "fixes/GrassShapeRace.h"
#include "fixes/WorldStreaming.h"
#include "fixes/InteriorCoordinateLimit.h"
#include "fixes/MergedScenery.h"
#include "fixes/Mannequins.h"
#include "fixes/MaterialRelease.h"
#include "fixes/MissingCollision.h"
#include "fixes/MixedTints.h"
#include "fixes/MissingMasters.h"
#include "fixes/MissingPathData.h"
#include "fixes/MovedMaterialSwaps.h"
#include "fixes/NamelessActorValues.h"
#include "fixes/BoughtDisplayItems.h"
#include "fixes/ForeignClothes.h"
#include "fixes/SlotlessArmor.h"
#include "fixes/ConvertedBodyParts.h"
#include "fixes/ConvertedFaces.h"
#include "fixes/ConvertedGunPose.h"
#include "fixes/ObjectCloth.h"
#include "fixes/ClothOffScreen.h"
#include "fixes/MusicContinuity.h"
#include "fixes/DialogueConditionScope.h"
#include "fixes/EngineErrors.h"
#include "fixes/JobThreads.h"
#include "fixes/OverloadedLand.h"
#include "fixes/FurnitureTiming.h"
#include "fixes/LoadCleanup.h"
#include "fixes/LongEffects.h"
#include "fixes/PapyrusNoWait.h"
#include "fixes/PipboySort.h"
#include "fixes/QuestLoad.h"
#include "fixes/PatrolStartAtNearest.h"
#include "fixes/LongArchiveLists.h"
#include "fixes/AnimationSets.h"
#include "fixes/PluginLimit.h"
#include "fixes/SilentExits.h"
#include "fixes/PeopleCrashes.h"
#include "fixes/PowerGridItems.h"
#include "fixes/PrecombineIndex.h"
#include "fixes/PreviewChange.h"
#include "fixes/PrevisGuard.h"
#include "fixes/SafeSaves.h"
#include "fixes/RipePlants.h"
#include "fixes/RecordCheck.h"
#include "fixes/PluginLists.h"
#include "fixes/PluginNameFormat.h"
#include "fixes/RecordParts.h"
#include "fixes/ScaleformFastStrings.h"
#include "fixes/ScaleformFirstInit.h"
#include "fixes/ScaleformHeap.h"
#include "fixes/MenuWaitsForRenderer.h"
#include "fixes/StartOrder.h"
#include "fixes/StartTimes.h"
#include "fixes/StoryConditionScope.h"
#include "fixes/StreamerAtomicSignal.h"
#include "fixes/StreamerColdList.h"
#include "fixes/StreamerSlots.h"
#include "fixes/StuckLod.h"
#include "fixes/SceneRepairs.h"
#include "fixes/SunShadowCasters.h"
#include "fixes/TalkingObjects.h"
#include "fixes/TextureRequests.h"
#include "fixes/TextureUploadWait.h"
#include "fixes/DrawPackets.h"
#include "fusionframework/scenery/Combiner.h"
#include "scenery/CombinerInternal.h"
#include "fixes/TorchHand.h"
#include "fixes/XdiReferences.h"
#include "fixes/EnglishText.h"
#include "fixes/SpellPreload.h"
#include "fixes/VideoFill.h"
#include "fixes/VisibilityChanges.h"
#include "fixes/WetnessMaterialFlag.h"
#include "fixes/WornEffects.h"
#include "fixes/WorldCrashes.h"
#include "modelswap/ModelSwap.h"
#include "lightlod/LightLOD.h"
#include "loadscreens/LoadScreens.h"
#include "sky/Clouds.h"
#include "weather/Weather.h"
#include "music/BattleMusic.h"
#include "terrain/DenseLand.h"
#include "origins/Origins.h"
#include "reputation/Registry.h"
#include "GraphNamesInternal.h"
#include "LegacyMods.h"
#include "minhook/HookThreads.h"
#include "powerarmor/Storage.h"
#include "stash/Stash.h"
#include "WorkshopJournal.h"
#include "WorkshopSession.h"
#include "WorkshopLayers.h"
#include "tes/Progression.h"
#include "tes/Tes.h"
#include "game/MenuFramework.h"

extern "C" F4SE::PluginVersionData F4SEPlugin_Version;

namespace fusionframework::vendors {
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
namespace quicktrade {
void Install();
}
}

namespace fusionframework::alternatestart {
void CheckSelection();
void ShowSwitchedOff();
void ApplySuppression();
void WatchMirror(bool newGame);
void InstallIntroRoute();
bool RegisterPapyrus();
}

namespace fusionframework::perksystem {
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
void Refresh();
}

namespace fusionframework::languages {
void Init();
}

namespace fusionframework::saverefusal {
void Install();
}

namespace fusionframework::worldlimits {
void Install();
void Apply();
}

namespace fusionframework::talkdistance {
void Apply();
}

namespace fusionframework::condition {
void InvalidateSelections();
void BeforeLoad();
void AfterLoad();
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}

namespace fusionframework::pipboy {
void Install();
void BeforeLoad();
void AfterLoad();
}

namespace fusionframework::lefthand {
// kPreLoadGame / kNewGame: forgets every actor's remembered hands.
void Reset();
// kPreSaveGame / kPostSaveGame: left weapons are not worn while the game writes its save, or they load into the right hand.
void BeforeSave();
void AfterSave();
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}

namespace {
const bool earlyLog = fusionframework::dll_log::Start("FusionFramework");
const auto progression = fusionframework::tes::progression::CoSave();
const auto origins = fusionframework::origins::CoSave();

void Save(const F4SE::SerializationInterface* serial)
{
    fusionframework::vendors::Save(serial);
    fusionframework::perksystem::Save(serial);
    fusionframework::condition::Save(serial);
    fusionframework::lefthand::Save(serial);
    fusionframework::precombined::internal::Save(serial);
    fusionframework::workshop::layers::Save(serial);
    fusionframework::networks::Save(serial);
    progression.save(serial);
    origins.save(serial);
    fusionframework::reputation::registry::Save(serial);
}

void Revert(const F4SE::SerializationInterface*)
{
    fusionframework::vendors::Revert();
    fusionframework::perksystem::Revert();
    fusionframework::condition::Revert();
    fusionframework::lefthand::Revert();
    fusionframework::precombined::internal::Revert();
    fusionframework::workshop::layers::Revert();
    fusionframework::networks::Revert();
    progression.revert();
    origins.revert();
    fusionframework::reputation::registry::Revert();
}

void Load(const F4SE::SerializationInterface* serial)
{
    Revert(serial);
    std::uint32_t type{}, version{}, length{};
    while (serial->GetNextRecordInfo(type, version, length))
        if (!fusionframework::vendors::Load(serial, type, version, length) &&
            !fusionframework::perksystem::Load(serial, type, version, length) &&
            !fusionframework::condition::Load(serial, type, version, length) &&
            !fusionframework::lefthand::Load(serial, type, version, length) &&
            !fusionframework::precombined::internal::Load(serial, type, version, length) &&
            !fusionframework::workshop::layers::Load(serial, type, version, length) &&
            !fusionframework::networks::Load(serial, type, version, length) &&
            !origins.load(serial, type, version, length) &&
            !fusionframework::reputation::registry::Load(serial, type, version, length))
            progression.load(serial, type, version, length);
}

fusionfixes::Settings fixes;

class DismissSettingsNotice final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t) override {}
};

// Settings files that failed since the last notice, once each; the Fusion Settings page also lists them while they last.
void ShowSettingsProblems()
{
    std::string text;
    for (const auto& problem : fusionframework::config::TakeUnshownProblems()) text += (text.empty() ? "" : "\n\n") + problem.text;
    if (text.empty()) return;
    F4SE::GetTaskInterface()->AddUITask([text] {
        if (auto* manager = RE::MessageMenuManager::GetSingleton())
            manager->Create("", text.c_str(), new DismissSettingsNotice, RE::WARNING_TYPES::kDefault, fusionframework::translations::Text("OK").c_str());
    });
}

// Before Main::StartUp starts the streamer threads.
void InstallSwitchedFixes()
{
    const auto toml = fusionframework::FrameworkToml().Load();
    fixes = fusionfixes::ReadSettings(toml);
    ::SetEnvironmentVariableW(FUSION_OWN_THREADS_VARIABLE, fixes.ownThreadHooks ? L"1" : nullptr);
    fusionframework::precombined::internal::devObjectTables = toml.GetBool("Precombines", "bDevObjectTables", false);
    fusionfixes::slots::Install(fixes.streamerTombstoneRebuild);
    fusionfixes::coldlist::Install(fixes.streamerColdListFix);
    fusionfixes::atomicsignal::Install(fixes.streamerAtomicSignal);
    fusionfixes::prefetch::Install(fixes.bsFilePrefetchLifetime);
    fusionfixes::faststrings::Install(fixes.scaleformFastStrings);
    fusionfixes::havokworkers::Install(fixes.havokWorkers);
    if (fixes.jointAngleWrap) fusionfixes::anglewrap::Install();
    if (fixes.looseItemCollision) fusionfixes::crashguards::InstallLooseItemCollision();
    if (fixes.handPoses) fusionfixes::crashguards::InstallHandPoses();
    if (fixes.archiveFolders) fusionfixes::crashguards::InstallArchiveFolders();
    if (fixes.longArchiveLists) fusionfixes::longarchivelists::Install();
    if (fixes.silentExits) fusionfixes::silentexits::Install();
    fusionfixes::crashguards::InstallSeatOfNoOne();
    fusionfixes::crashguards::InstallUnloadedWhileAnimating();
    if (fixes.wetnessMaterialFlag) fusionfixes::wetnessflag::Install();
    // Objects without a base object already crash while the plugins load.
    if (fixes.worldCrashes) fusionfixes::worldcrashes::Install();
    if (fixes.spellPreload) fusionfixes::spellpreload::Install();
    if (fixes.missingMasters) fusionfixes::missingmasters::Install();
    // Other plugins look actor values up in F4SE's first message after the plugins load.
    if (fixes.namelessActorValues) fusionfixes::namelessactorvalues::Install();
    if (fixes.faceShapeRace) fusionfixes::faceshaperace::Install();
    if (fixes.englishText) fusionfixes::englishtext::Install();
    if (fixes.mixedTints) fusionfixes::mixedtints::Install();
    if (fixes.interfaceArchiveOnDisk) fusionfixes::interfacearchive::Install();
    if (fixes.smallPluginCache) fusionfixes::pluginpages::Install();
    fusionframework::archives::Install(fusionframework::archives::ReadSettings(toml));
    // Quests that run from the start link their scenes while the plugins load.
    fusionfixes::scenetopics::Install();
    if (fixes.knownQuestPlaces) fusionfixes::questload::InstallPlaces();
    // The engine registers every plugin's CDX during data init, long before kGameDataReady.
    fusionfixes::precombineindex::Install(fixes.precombineOverflowIndex);
    // Plugins that are not masters are checked against the bakes during data init too.
    fusionfixes::previsguard::Install();
    // The first Main::Swap runs before kGameDataReady.
    if (fixes.scaleformFirstInit) fusionfixes::scaleforminit::Install();
    if (fixes.menuWaitsForRenderer) fusionfixes::menuwaitsforrenderer::Install();
    if (fixes.videosFillScreen) fusionfixes::videofill::Install();
    if (fixes.materialRelease) fusionfixes::materialrelease::Install();
    if (fixes.textureUploadWait) fusionfixes::textureuploadwait::Install();
    if (fixes.textureRequests) fusionfixes::texturerequests::Install();
    if (fixes.visibilityChanges) fusionfixes::visibilitychanges::Install();
    if (fixes.mergedScenery) fusionfixes::mergedscenery::Install();
    if (fixes.scaleformHeap) fusionfixes::scaleformheap::Install();
    if (fixes.brokenFiles) fusionfixes::brokenfiles::Install();
    // The plugins are read and linked before kGameDataReady.
    if (fixes.pluginLists) fusionfixes::pluginlists::Install();
    if (fixes.recordParts) fusionfixes::recordparts::Install();
    if (fixes.startOrder) fusionfixes::startorder::Install();
    if (fixes.enableParentRace) fusionfixes::enableparent::Install();
    if (fixes.percentInPluginName) fusionfixes::pluginname::Install();
    if (fixes.startTimes) fusionfixes::starttimes::Install();
    fusionfixes::cellsearch::Install();
    fusionfixes::engineerrors::InstallShine(fixes.seeThroughShine);
    fusionfixes::jobthreads::InstallPriority();
    if (fixes.moreReflections) fusionfixes::scene::InstallReflections();
    // Before the first model file is read.
    if (fixes.drawPackets) fusionfixes::drawpackets::Install();
    // On the main thread, and before it can wait for the game data.
    fusionfixes::loadingwait::Install();
}

void LogHookThreads()
{
    const auto cost = FusionHookThreadStats();
    spdlog::info("hooks: looked up the threads to pause {} times in {:.1f} ms, {} threads each time ({})", cost.lists, cost.milliseconds,
        cost.lists ? cost.threads / cost.lists : 0, fixes.ownThreadHooks ? "the game's own" : "every program's");
}

void LogRecordFixes()
{
    fusionfixes::pluginlists::LogTotals();
    fusionfixes::recordparts::LogTotals();
    fusionfixes::enableparent::LogTotals();
    fusionfixes::cellsearch::LogTotals();
}

void OnMessage(F4SE::MessagingInterface::Message* message)
{
    switch (message->type) {
    case F4SE::MessagingInterface::kPostLoad:
        // Plugins loaded ahead of Framework can request terrain edits at game data ready.
        fusionframework::worldlimits::Install();
        fusionframework::legacy::DetectDlls();
        fusionframework::archives::InstallLz4Frames();
        fusionframework::stash::OnPostLoad();
        fusionframework::powerarmor::storage::ProvideFusionPapyrus();
        break;
    case F4SE::MessagingInterface::kGameDataReady:
        // Also sent before the game drops its plugins, and once it has read them again.
        fusionfixes::cellsearch::Forget();
        fusionframework::precombined::internal::InstallVisibility();
        fusionframework::scenery::combiner::Start();
        fusionframework::translations::Load("FusionFramework");
        if (fixes.attachPoints || fixes.recordCheck) fusionfixes::recordcheck::Run(fixes.attachPoints, fixes.recordCheck);
        fusionfixes::survivalfood::Apply();
        fusionfixes::hiddenweapon::Install();
        if (fixes.pluginLimit) fusionfixes::pluginlimit::Install();
        fusionfixes::longarchivelists::LogLists();
        if (fixes.missingMasters) fusionfixes::missingmasters::InstallMessage();
        if (fixes.combatAttackLocation) fusionfixes::attacklocation::Install();
        if (fixes.peopleCrashes) fusionfixes::peoplecrashes::Install();
        if (fixes.animationSets) fusionfixes::animationsets::Install();
        if (fixes.interiorCoordinateLimit) fusionfixes::interiorlimit::Install();
        if (fixes.missingCollision) fusionfixes::missingcollision::Install();
        if (fixes.ripePlants) fusionfixes::ripeplants::Install();
        if (fixes.wornEffects) fusionfixes::worneffects::Install();
        fusionfixes::brokenfiles::LogSilentThunder();
        if (fixes.pathAndPowerGuards) {
            fusionfixes::missingpathdata::Install();
            fusionfixes::powergriditems::Install();
        }
        if (fixes.patrolStartAtNearest) fusionfixes::patrol::Install();
        if (fixes.objectCloth) fusionfixes::objectcloth::Install();
        if (fixes.clothOffScreen) fusionfixes::clothoffscreen::Install();
        if (fixes.musicContinuity) fusionfixes::musiccontinuity::Install();
        if (fixes.dialogueConditionScope && !fusionfixes::dialoguescope::Install())
            spdlog::error("dialogue condition scope unavailable");
        fusionfixes::talkingobjects::Install();
        if (fixes.autoCalcHealth) fusionfixes::autocalchealth::Install();
        if (fixes.storyConditionScope && !fusionfixes::storyscope::Install())
            spdlog::error("story condition scope unavailable");
        if (fixes.grassShapeRace) fusionfixes::grassrace::Install();
        if (fixes.directionalLoadingPriority || fixes.predictiveCellLoading || fixes.predictiveGeometryLoading)
            fusionfixes::streaming::Install(fixes.directionalLoadingPriority, fixes.predictiveCellLoading, fixes.predictiveGeometryLoading);
        if (fixes.resourceWorkerWake) fusionfixes::streaming::InstallResourceWake();
        if (fixes.deferGeometryRetries || fixes.adaptiveReferenceBudget)
            fusionfixes::streaming::InstallReferenceProcessing(fixes.deferGeometryRetries, fixes.adaptiveReferenceBudget);
        if (fixes.resourceBatch) fusionfixes::streaming::InstallResourceBatch();
        if (fixes.shapeBatch) fusionfixes::streaming::InstallShapeBatch();
        if (fixes.flightDetail) fusionfixes::flightdetail::Install(fixes.flightObjects);
        if (fixes.inputDeviceSwitch) fusionfixes::inputdevice::Install();
        fusionfixes::engineerrors::Install();
        fusionfixes::jobthreads::Install();
        fusionfixes::inputpolling::Install();
        if (fixes.freezeReports) fusionfixes::freezereporter::Install();
        fusionfixes::memorylog::Install();
        if (fixes.collisionMarkerOverlap) fusionfixes::markeroverlap::Install();
        if (fixes.stuckLod) fusionfixes::stucklod::Install();
        if (fixes.saveWriteCheck) fusionfixes::safesaves::InstallWriteCheck();
        if (fixes.cutOffSaves) fusionfixes::safesaves::InstallLoadCheck();
        fusionfixes::suncasters::Install();
        fusionfixes::scene::Install();
        fusionfixes::previsguard::ReadAhead();
        fusionfixes::papyrusnowait::Install();
        fusionfixes::questload::Install();
        fusionfixes::loadcleanup::Install();
        fusionfixes::pipboysort::Install();
        fusionfixes::longeffects::Install();
        if (fixes.furnitureTiming) fusionfixes::furnituretiming::Install();
        fusionfixes::legacytravel::Install();
        fusionfixes::legacyforcegreet::Install();
        fusionfixes::playernameinlines::Install();
        fusionfixes::legacyloaddoors::Install();
        fusionfixes::legacyterminals::Install();
        fusionfixes::legacycellnames::Install();
        fusionfixes::movedmaterialswaps::Install();
        fusionfixes::slotlessarmor::Install();
        fusionfixes::foreignclothes::Install();
        fusionfixes::boughtdisplayitems::Install();
        fusionfixes::mannequins::Install();
        fusionfixes::convertedbodyparts::Install();
        fusionfixes::convertedfaces::Install();
        fusionfixes::convertedgunpose::Install();
        fusionfixes::previewchange::Install();
        fusionfixes::raceswitchtints::Install();
        fusionfixes::storehudcolors::Install();
        fusionfixes::torchhand::Install();
        fusionfixes::xdireferences::Install();
        if (fixes.closestLocAlias) fusionfixes::closestlocalias::Install();
        if (fixes.contactSearch || !fusionfixes::contactsearch::RequiredBy().empty()) fusionfixes::contactsearch::Install();
        fusionframework::saverefusal::Install();
        fusionframework::worldlimits::Apply();
        fusionframework::alternatestart::CheckSelection();
        fusionframework::alternatestart::ApplySuppression();
        fusionframework::alternatestart::InstallIntroRoute();
        fusionframework::pipboy::Install();
        fusionui::gamestyle::SetWorldStyleSource(fusionframework::world::Style);
        if (fusionframework::FrameworkToml().Load().GetBool("BattleMusic", "bEnabled", true))
            fusionframework::battlemusic::Install();
        fusionframework::loadscreens::Install();
        if (fusionframework::FrameworkToml().Load().GetBool("Clouds", "bEnabled", true))
            fusionframework::clouds::Install();
        if (fusionframework::FrameworkToml().Load().GetBool("ModelSwaps", "bEnabled", true))
            fusionframework::modelswap::Install();
        fusionframework::graphnames::internal::LoadCatalogs();
        fusionframework::denseland::Install();
        if (fixes.overloadedLand) fusionfixes::overloadedland::Install();
        fusionframework::vendors::quicktrade::Install();
        fusionframework::activatechoices::InstallSecondPrompt();
        fusionframework::origins::Install();
        fusionframework::reputation::registry::Install();
        fusionframework::stash::Install();
        fusionframework::powerarmor::storage::Install();
        // Reads the RepairKits files now, so their mistakes reach the log without a condition mod.
        fusionframework::condition::RepairKits();
        fusionframework::itemrender::Install();
        fusionframework::talkdistance::Apply();
        break;
    case F4SE::MessagingInterface::kGameLoaded:
        LogHookThreads();
        LogRecordFixes();
        fusionfixes::starttimes::LogStart();
        fusionframework::alternatestart::ShowSwitchedOff();
        if (fixes.smallPluginCache) spdlog::info("{} at the main menu", fusionfixes::pluginpages::Use());
        break;
    case F4SE::MessagingInterface::kNewGame:
        fusionframework::scenery::combiner::RevertAll();
        fusionfixes::streaming::Reset();
        fusionfixes::flightdetail::Reset();
        fusionfixes::stucklod::Reset();
        fusionfixes::worneffects::Reset();
        fusionframework::lightlod::ForgetLiveState();
        ShowSettingsProblems();
        fusionframework::itemrender::BeforeLoad();
        fusionframework::alternatestart::ApplySuppression();
        fusionframework::alternatestart::WatchMirror(true);
        fusionframework::pipboy::BeforeLoad();
        fusionframework::pipboy::AfterLoad();
        fusionframework::perksystem::Refresh();
        fusionframework::networks::Revert();
        fusionframework::networks::OnGameLoaded();
        fusionframework::powerarmor::storage::OnGameLoaded();
        fusionframework::condition::InvalidateSelections();
        fusionframework::condition::Revert();
        fusionframework::condition::AfterLoad();
        origins.revert();
        fusionframework::origins::OnGameLoaded();
        fusionframework::reputation::registry::Refresh();
        fusionframework::lefthand::Reset();
        fusionframework::workshop::journal::Revert();
        fusionframework::workshop::session::Revert();
        fusionfixes::handlepool::OnGameLoaded();
        break;
    case F4SE::MessagingInterface::kPreLoadGame:
        fusionfixes::starttimes::BeforeLoad();
        fusionfixes::memorylog::Note("a save starts to load");
        fusionfixes::streaming::Reset();
        fusionfixes::flightdetail::Reset();
        fusionfixes::stucklod::Reset();
        fusionfixes::worneffects::Reset();
        fusionframework::lightlod::ForgetLiveState();
        fusionframework::scenery::combiner::RevertAll();
        fusionfixes::anglewrap::LogCaught();
        fusionframework::alternatestart::ApplySuppression();
        fusionframework::alternatestart::WatchMirror(false);
        fusionframework::itemrender::BeforeLoad();
        fusionframework::pipboy::BeforeLoad();
        fusionframework::condition::InvalidateSelections();
        fusionframework::condition::BeforeLoad();
        fusionframework::reputation::registry::BeforeLoad();
        fusionframework::lefthand::Reset();
        fusionframework::workshop::journal::Revert();
        fusionframework::workshop::session::Revert();
        break;
    case F4SE::MessagingInterface::kPreSaveGame:
        fusionframework::networks::OnPreSave();
        fusionframework::lefthand::BeforeSave();
        fusionframework::workshop::session::BeforeSave();
        fusionframework::workshop::layers::BeforeSave();
        break;
    case F4SE::MessagingInterface::kPostSaveGame:
        fusionfixes::anglewrap::LogCaught();
        LogRecordFixes();
        fusionframework::lefthand::AfterSave();
        fusionframework::workshop::session::AfterSave();
        fusionframework::workshop::layers::AfterSave();
        break;
    case F4SE::MessagingInterface::kPostLoadGame:
        fusionfixes::starttimes::AfterLoad();
        LogRecordFixes();
        fusionfixes::memorylog::Note("the save is read");
        ShowSettingsProblems();
        if (message->data) fusionfixes::questscenes::AfterLoad();
        if (message->data) fusionframework::pipboy::AfterLoad();
        if (message->data) fusionframework::modelswap::OnGameLoaded();
        if (message->data) {
            fusionframework::networks::OnGameLoaded();
            fusionframework::powerarmor::storage::OnGameLoaded();
        }
        fusionframework::perksystem::Refresh();
        fusionframework::condition::InvalidateSelections();
        if (message->data) fusionframework::condition::AfterLoad();
        if (message->data) fusionframework::origins::OnGameLoaded();
        if (message->data) fusionframework::reputation::registry::Refresh();
        if (message->data) fusionfixes::handlepool::OnGameLoaded();
        break;
    default:
        break;
    }
    fusionframework::tes::OnMessage(message);
    bridge::OnMessage(message);
    fusionui::game::OnF4SEMessage(message);
}
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_Release4()
{
    return fusionframework::require::kFramework.version;
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_Release3()
{
    return fusionframework::require::kFrameworkOlderLines[2].version;
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_Release()
{
    return fusionframework::require::kFrameworkOlderLines[1].version;
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_Version()
{
    return fusionframework::require::kFrameworkOlderLines[0].version;
}

// The pre-NG F4SE on 1.10.163 reads only this classic export; NG/AE F4SE read F4SEPlugin_Version.
F4SE_EXPORT bool F4SEAPI F4SEPlugin_Query(const F4SE::QueryInterface* a_f4se, F4SE::PluginInfo* a_info)
{
    if (!a_f4se || !a_info) return false;
    if (a_f4se->RuntimeVersion() != F4SE::RUNTIME_1_10_163) return false;
    a_info->infoVersion = F4SE::PluginInfo::kVersion;
    a_info->name = "FusionFramework";
    a_info->version = F4SEPlugin_Version.pluginVersion;
    return true;
}

// Every mod looks an address up in this file the moment it first needs it. While an arrival keeps the disk busy, one look-up can stop the
// game for many frames. Once read, the pages come from memory.
static void KeepAddressTableInMemory()
{
    std::thread([path = std::format("Data/F4SE/Plugins/version-{}.bin", REX::FModule::GetExecutingModule().GetFileVersion().string("-"))] {
        std::ifstream table(path, std::ios::binary);
        std::vector<char> part(1 << 20);
        std::size_t read = 0;
        while (table.read(part.data(), static_cast<std::streamsize>(part.size())) || table.gcount()) read += static_cast<std::size_t>(table.gcount());
        spdlog::info("Address table {}: {} KB read ahead", path, read / 1024);
    }).detach();
}

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    F4SE::InitInfo info{};
    info.log = false;
    F4SE::Init(a_f4se, info);
    fusionframework::dll_log::Open("FusionFramework");
    KeepAddressTableInMemory();
    InstallSwitchedFixes();
    fusionui::game::MenuFramework::Install();
    fusionframework::weather::Publish();
    fusionframework::lightlod::Publish();
    // Tells Fusion Shaders, which had the stuck LOD and overloaded land fixes, that this DLL has them.
    static constexpr std::uint32_t landFixes = sizeof(landFixes);
    fusionframework::api::Publish("FusionFramework.LandFixes", &landFixes);
    fusionframework::languages::Init();
    if (auto* serial = F4SE::GetSerializationInterface()) {
        serial->SetUniqueID('FFWK');
        serial->SetSaveCallback(Save);
        serial->SetLoadCallback(Load);
        serial->SetRevertCallback(Revert);
    }
    if (!fusionframework::alternatestart::RegisterPapyrus()) spdlog::error("alternate start Papyrus registration failed");
    if (!fusionframework::travel::RegisterPapyrus()) spdlog::error("travel Papyrus registration failed");
    if (!fusionframework::powerarmor::storage::RegisterPapyrus()) spdlog::error("power armor Papyrus registration failed");
    // Registered at load: the Papyrus interface queues the callback until the VM exists.
    if (const auto* papyrus = F4SE::GetPapyrusInterface(); !papyrus || !papyrus->Register(fusionframework::reputation::registry::RegisterNatives))
        spdlog::error("reputation Papyrus registration failed");
    fusionframework::tes::Init();
    if (auto* messaging = F4SE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage))
        spdlog::error("FusionFramework: F4SE messaging listener failed; no Fusion UI window will open");
    spdlog::info("FusionFramework {}.{}.{} loaded", FUSIONFRAMEWORK_VERSION_MAJOR, FUSIONFRAMEWORK_VERSION_MINOR,
                 FUSIONFRAMEWORK_VERSION_PATCH);
    return true;
}
