#include "fusionframework/DllLog.h"
#include "fusionframework/Game.h"
#include "fusionframework/Require.h"
#include "game/Host.h"
#include "fixes/CombatAttackLocationFix.h"
#include "fixes/InteriorCoordinateLimit.h"
#include "fixes/StoryConditionScope.h"

extern "C" F4SE::PluginVersionData F4SEPlugin_Version;

namespace fusionframework::vendors {
void Save(const F4SE::SerializationInterface* serial);
bool Load(const F4SE::SerializationInterface* serial, std::uint32_t type, std::uint32_t version, std::uint32_t length);
void Revert();
}

namespace fusionframework::alternatestart {
void CheckSelection();
void ApplySuppression();
bool RegisterPapyrus();
}

namespace {
const bool earlyLog = fusionframework::dll_log::Start("FusionFramework");

void Save(const F4SE::SerializationInterface* serial)
{
    fusionframework::vendors::Save(serial);
}

void Revert(const F4SE::SerializationInterface*)
{
    fusionframework::vendors::Revert();
}

void Load(const F4SE::SerializationInterface* serial)
{
    Revert(serial);
    std::uint32_t type{}, version{}, length{};
    while (serial->GetNextRecordInfo(type, version, length))
        fusionframework::vendors::Load(serial, type, version, length);
}

void OnMessage(F4SE::MessagingInterface::Message* message)
{
    switch (message->type) {
    case F4SE::MessagingInterface::kGameDataReady:
        fusionfixes::attacklocation::Install();
        fusionfixes::interiorlimit::Install();
        if (!fusionfixes::storyscope::Install()) spdlog::error("story condition scope unavailable");
        fusionframework::alternatestart::CheckSelection();
        fusionframework::alternatestart::ApplySuppression();
        break;
    case F4SE::MessagingInterface::kNewGame:
    case F4SE::MessagingInterface::kPreLoadGame:
        fusionframework::alternatestart::ApplySuppression();
        break;
    default:
        break;
    }
    fusionui::game::OnF4SEMessage(message);
}
}

extern "C" __declspec(dllexport) std::uint32_t FusionFramework_Version()
{
    return fusionframework::require::kFramework.version;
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
    if (auto* serial = F4SE::GetSerializationInterface()) {
        serial->SetUniqueID('FFWK');
        serial->SetSaveCallback(Save);
        serial->SetLoadCallback(Load);
        serial->SetRevertCallback(Revert);
    }
    if (!fusionframework::alternatestart::RegisterPapyrus()) spdlog::error("alternate start Papyrus registration failed");
    if (auto* messaging = F4SE::GetMessagingInterface(); !messaging || !messaging->RegisterListener(OnMessage))
        spdlog::error("FusionFramework: F4SE messaging listener failed; no Fusion UI window will open");
    spdlog::info("FusionFramework {}.{}.{} loaded", FUSIONFRAMEWORK_VERSION_MAJOR, FUSIONFRAMEWORK_VERSION_MINOR,
                 FUSIONFRAMEWORK_VERSION_PATCH);
    return true;
}
