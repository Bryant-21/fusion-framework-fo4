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
#include "ContainerNetworks.h"
#include "game/Host.h"
#include "animation/AnimationBridge.h"
#include "archives/ArchiveSettings.h"
#include "fixes/AutoCalcHealth.h"
#include "fixes/BSFilePrefetch.h"
#include "fixes/ClosestLocAlias.h"
#include "fixes/CollisionMarkerOverlap.h"
#include "fixes/LegacyCellNames.h"
#include "fixes/LegacyLoadDoors.h"
#include "fixes/RaceSwitchTints.h"
#include "fixes/StoreHudColors.h"
#include "fixes/LegacyForceGreet.h"
#include "fixes/LegacyTerminals.h"
#include "fixes/LegacyTravelArrival.h"
#include "fixes/CombatAttackLocationFix.h"
#include "fixes/ContactSearch.h"
#include "fixes/HavokWorkers.h"
#include "fixes/JointAngleWrap.h"
#include "fixes/FixSettings.h"
#include "fixes/InputDevice.h"
#include "fixes/GrassShapeRace.h"
#include "fixes/WorldStreaming.h"
#include "fixes/InteriorCoordinateLimit.h"
#include "fixes/ObjectCloth.h"
#include "fixes/ClothOffScreen.h"
#include "fixes/MusicContinuity.h"
#include "fixes/DialogueConditionScope.h"
#include "fixes/OverloadedLand.h"
#include "fixes/PatrolStartAtNearest.h"
#include "fixes/PrecombineIndex.h"
#include "fixes/ScaleformFastStrings.h"
#include "fixes/ScaleformFirstInit.h"
#include "fixes/ScaleformHeap.h"
#include "fixes/MenuWaitsForRenderer.h"
#include "fixes/StoryConditionScope.h"
#include "fixes/StreamerAtomicSignal.h"
#include "fixes/StreamerColdList.h"
#include "fixes/StreamerSlots.h"
#include "fixes/StuckLod.h"
#include "fixes/EnglishText.h"
#include "fixes/SpellPreload.h"
#include "fixes/WetnessMaterialFlag.h"
#include "modelswap/ModelSwap.h"
#include "lightlod/LightLOD.h"
#include "loadscreens/LoadScreens.h"
#include "sky/Clouds.h"
#include "weather/Weather.h"
#include "music/BattleMusic.h"
#include "terrain/DenseLand.h"
#include "origins/Origins.h"
#include "reputation/Registry.h"
#include "LegacyMods.h"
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
void ApplySuppression();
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
    const auto toml = fusionframework::config::LoadPluginToml("FusionFramework");
    fixes = fusionfixes::ReadSettings(toml);
    fusionframework::precombined::internal::devObjectTables = toml.GetBool("Precombines", "bDevObjectTables", false);
    fusionfixes::slots::Install(fixes.streamerTombstoneRebuild);
    fusionfixes::coldlist::Install(fixes.streamerColdListFix);
    fusionfixes::atomicsignal::Install(fixes.streamerAtomicSignal);
    fusionfixes::prefetch::Install(fixes.bsFilePrefetchLifetime);
    fusionfixes::faststrings::Install(fixes.scaleformFastStrings);
    fusionfixes::havokworkers::Install(fixes.havokWorkers);
    if (fixes.jointAngleWrap) fusionfixes::anglewrap::Install();
    if (fixes.wetnessMaterialFlag) fusionfixes::wetnessflag::Install();
    if (fixes.spellPreload) fusionfixes::spellpreload::Install();
    if (fixes.englishText) fusionfixes::englishtext::Install();
    fusionframework::archives::Install(fusionframework::archives::ReadSettings(toml));
    // The engine registers every plugin's CDX during data init, long before kGameDataReady.
    fusionfixes::precombineindex::Install(fixes.precombineOverflowIndex);
    // The first Main::Swap runs before kGameDataReady.
    if (fixes.scaleformFirstInit) fusionfixes::scaleforminit::Install();
    if (fixes.menuWaitsForRenderer) fusionfixes::menuwaitsforrenderer::Install();
    if (fixes.scaleformHeap) fusionfixes::scaleformheap::Install();
}

void OnMessage(F4SE::MessagingInterface::Message* message)
{
    switch (message->type) {
    case F4SE::MessagingInterface::kPostLoad:
        // Plugins loaded ahead of Framework can request terrain edits at game data ready.
        fusionframework::worldlimits::Install();
        fusionframework::legacy::DetectDlls();
        fusionframework::stash::OnPostLoad();
        fusionframework::powerarmor::storage::ProvideFusionPapyrus();
        break;
    case F4SE::MessagingInterface::kGameDataReady:
        fusionframework::precombined::internal::InstallVisibility();
        fusionframework::translations::Load("FusionFramework");
        if (fixes.combatAttackLocation) fusionfixes::attacklocation::Install();
        if (fixes.interiorCoordinateLimit) fusionfixes::interiorlimit::Install();
        if (fixes.patrolStartAtNearest) fusionfixes::patrol::Install();
        if (fixes.objectCloth) fusionfixes::objectcloth::Install();
        if (fixes.clothOffScreen) fusionfixes::clothoffscreen::Install();
        if (fixes.musicContinuity) fusionfixes::musiccontinuity::Install();
        if (fixes.dialogueConditionScope && !fusionfixes::dialoguescope::Install())
            spdlog::error("dialogue condition scope unavailable");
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
        if (fixes.inputDeviceSwitch) fusionfixes::inputdevice::Install();
        if (fixes.collisionMarkerOverlap) fusionfixes::markeroverlap::Install();
        if (fixes.stuckLod) fusionfixes::stucklod::Install();
        fusionfixes::legacytravel::Install();
        fusionfixes::legacyforcegreet::Install();
        fusionfixes::legacyloaddoors::Install();
        fusionfixes::legacyterminals::Install();
        fusionfixes::legacycellnames::Install();
        fusionfixes::raceswitchtints::Install();
        fusionfixes::storehudcolors::Install();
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
        if (fusionframework::FrameworkToml().Load().GetBool("LoadScreens", "bEnabled", true))
            fusionframework::loadscreens::Install();
        if (fusionframework::FrameworkToml().Load().GetBool("Clouds", "bEnabled", true))
            fusionframework::clouds::Install();
        if (fusionframework::FrameworkToml().Load().GetBool("ModelSwaps", "bEnabled", true))
            fusionframework::modelswap::Install();
        fusionframework::denseland::Install();
        if (fixes.overloadedLand) fusionfixes::overloadedland::Install();
        fusionframework::vendors::quicktrade::Install();
        fusionframework::origins::Install();
        fusionframework::reputation::registry::Install();
        fusionframework::stash::Install();
        fusionframework::powerarmor::storage::Install();
        // Reads the RepairKits files now, so their mistakes reach the log without a condition mod.
        fusionframework::condition::RepairKits();
        fusionframework::itemrender::Install();
        fusionframework::talkdistance::Apply();
        break;
    case F4SE::MessagingInterface::kNewGame:
        fusionfixes::streaming::Reset();
        fusionfixes::stucklod::Reset();
        fusionframework::lightlod::ForgetLiveState();
        ShowSettingsProblems();
        fusionframework::itemrender::BeforeLoad();
        fusionframework::alternatestart::ApplySuppression();
        fusionframework::pipboy::BeforeLoad();
        fusionframework::pipboy::AfterLoad();
        fusionframework::perksystem::Refresh();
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
        break;
    case F4SE::MessagingInterface::kPreLoadGame:
        fusionfixes::streaming::Reset();
        fusionfixes::stucklod::Reset();
        fusionframework::lightlod::ForgetLiveState();
        fusionfixes::anglewrap::LogCaught();
        fusionframework::alternatestart::ApplySuppression();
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
        fusionframework::lefthand::AfterSave();
        fusionframework::workshop::session::AfterSave();
        fusionframework::workshop::layers::AfterSave();
        break;
    case F4SE::MessagingInterface::kPostLoadGame:
        ShowSettingsProblems();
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

F4SE_PLUGIN_LOAD(const F4SE::LoadInterface* a_f4se)
{
    F4SE::InitInfo info{};
    info.log = false;
    F4SE::Init(a_f4se, info);
    fusionframework::dll_log::Open("FusionFramework");
    fusionui::game::MenuFramework::Install();
    InstallSwitchedFixes();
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
