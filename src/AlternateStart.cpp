#include "fusionframework/Game.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Config.h"
#include "fusionframework/Paths.h"

#include <map>
#include <mutex>

namespace fusionframework::alternatestart {
namespace {
constexpr auto kScript = "FusionFramework:AlternateStart";
constexpr unsigned char kShipped[] = {
#include "FusionFramework.toml.h"
};

std::mutex registryMutex;
std::map<std::string, std::string, std::less<>> registry;

config::Store& Store()
{
    static config::Store store(paths::GameRoot() / "Data" / "F4SE" / "Plugins" / "FusionFramework.toml",
        {reinterpret_cast<const char*>(kShipped), sizeof(kShipped)});
    return store;
}

RE::BSFixedString SelectedNative(std::monostate)
{
    return RE::BSFixedString(Selected());
}

bool IsSelectedNative(std::monostate, RE::BSFixedString id)
{
    return IsSelected(id.c_str());
}

// Hides FO4's appearance menu (MQ101's mirror) on the UI thread; the caller waits for UI.IsMenuOpen("LooksMenu").
void CloseLooksMenu(std::monostate)
{
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([] {
        if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
            queue->AddMessage("LooksMenu", RE::UI_MESSAGE_TYPE::kHide);
            spdlog::info("alternate start: LooksMenu close queued on the UI thread");
        }
    });
}

bool Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod(kScript, "Selected", SelectedNative);
    vm->BindNativeMethod(kScript, "IsSelected", IsSelectedNative);
    vm->BindNativeMethod(kScript, "CloseLooksMenu", CloseLooksMenu);
    return true;
}
}

void Register(std::string_view id, std::string_view label)
{
    if (id == kVanilla || !IsValidId(id)) {
        spdlog::error("alternate start: invalid start id '{}' ({}) not registered", id, label);
        return;
    }
    const std::scoped_lock lock(registryMutex);
    registry.insert_or_assign(std::string{id}, std::string{label});
    spdlog::info("alternate start: registered {} ({})", id, label);
}

std::string Selected()
{
    return ParseStart(Store().Load().GetString("AlternateStart", "sStart", std::string{kVanilla}));
}

bool IsSelected(std::string_view id)
{
    return id != kVanilla && Selected() == id;
}

// Every consumer has registered by kGameDataReady (they register at plugin load).
void CheckSelection()
{
    const auto raw = Store().Load().GetString("AlternateStart", "sStart", std::string{kVanilla});
    const auto selected = ParseStart(raw);
    const std::scoped_lock lock(registryMutex);
    if (!IsValidId(Normalize(raw))) {
        spdlog::warn("alternate start: [AlternateStart] sStart=\"{}\" is not a start id; new games use the vanilla start",
                     raw);
    } else if (selected == kVanilla) {
        spdlog::info("alternate start: new games use the vanilla start ({} alternate starts registered)", registry.size());
    } else if (const auto found = registry.find(selected); found != registry.end()) {
        spdlog::info("alternate start: new games use {} ({})", selected, found->second);
    } else {
        spdlog::warn("alternate start: [AlternateStart] sStart=\"{}\" is provided by no loaded mod; new games use the "
                     "vanilla start", selected);
    }
}

bool RegisterPapyrus()
{
    auto* papyrus = F4SE::GetPapyrusInterface();
    return papyrus && papyrus->Register(Bind);
}
}
