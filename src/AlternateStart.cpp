#include "fusionframework/Game.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Config.h"
#include "fusionframework/Paths.h"
#include "GameIDs.h"

#include <atomic>
#include <map>
#include <mutex>
#include <vector>

namespace fusionframework::alternatestart {
namespace {
constexpr auto kScript = "FusionFramework:AlternateStart";
// Converted placed refs keep their source position; this only absorbs float rounding.
constexpr float kDoorRadius = 64.0F;
constexpr std::uint16_t kStartGameEnabled = 1 << 0;

struct Suppression {
    std::string id, plugin;
    std::vector<std::string> editorIDs;
};
std::vector<Suppression> suppressions;
std::vector<RE::TESQuest*> suppressedQuests;
std::atomic_int sexChoice{-1};

bool FromPlugin(const RE::TESForm& form, std::string_view plugin)
{
    const auto* file = form.GetFile(0);
    return file && SameName(file->GetFilename(), plugin);
}

RE::TESQuest* LookupQuest(std::string_view plugin, std::string_view editorID)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return nullptr;
    std::vector<RE::TESQuest*> quests;
    std::vector<QuestContent> contents;
    for (auto* quest : data->GetFormArray<RE::TESQuest>()) {
        if (quest && FromPlugin(*quest, plugin) && SameName(quest->GetFormEditorID(), editorID)) {
            quests.push_back(quest);
            contents.push_back({quest->stages.size(), quest->objectives.size(), quest->aliases.size()});
        }
    }
    const auto index = RichestQuest(contents);
    if (!index) return nullptr;
    if (quests.size() > 1)
        spdlog::info("alternate start: {} quests named {} in {}; using {:08X} ({} stages)", quests.size(), editorID, plugin,
                     quests[*index]->GetFormID(), contents[*index].stages);
    return quests[*index];
}

// A converted plugin can renumber records (BACUP grafts Fallout3.esm into the FalloutNV.esm output), so quests are
// found by EditorID, which FO4 keeps on TESQuest at runtime. Returned as Form: TESQuest has no safe packer.
RE::TESForm* FindQuest(std::monostate, RE::BSFixedString plugin, RE::BSFixedString editorID)
{
    auto* quest = LookupQuest(plugin.c_str(), editorID.c_str());
    if (!quest) spdlog::warn("alternate start: quest {} not in {}", editorID.c_str(), plugin.c_str());
    return quest;
}

// Placed refs keep no EditorID at runtime: a load door is the persistent teleport ref of the named worldspace
// standing at its source position.
RE::TESObjectREFR* FindLoadDoor(std::monostate, RE::BSFixedString plugin, RE::BSFixedString worldSpace, float x, float y,
                                float z)
{
    auto* data = RE::TESDataHandler::GetSingleton();
    if (!data) return nullptr;
    for (auto* world : data->GetFormArray<RE::TESWorldSpace>()) {
        if (!world || !world->persistentCell || !FromPlugin(*world, plugin.c_str()) ||
            !SameName(world->GetFormEditorID(), worldSpace.c_str()))
            continue;
        std::vector<RE::TESObjectREFR*> doors;
        std::vector<Point> points;
        world->persistentCell->ForEachReferenceInRange({x, y, z}, kDoorRadius, [&](RE::TESObjectREFR* ref) {
            if (ref->extraList && ref->extraList->HasType<RE::ExtraTeleport>()) {
                doors.push_back(ref);
                points.push_back({ref->GetPositionX(), ref->GetPositionY(), ref->GetPositionZ()});
            }
            return RE::BSContainer::ForEachResult::kContinue;
        });
        if (const auto index = NearestWithin(points, {x, y, z}, kDoorRadius)) return doors[*index];
        spdlog::warn("alternate start: no load door at ({}, {}, {}) in {} of {}", x, y, z, worldSpace.c_str(), plugin.c_str());
        return nullptr;
    }
    spdlog::warn("alternate start: worldspace {} not in {}", worldSpace.c_str(), plugin.c_str());
    return nullptr;
}

class SexChoiceCallback final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t button) override { sexChoice = button == 1 ? 1 : 0; }
};

// Male / Female message box; SexChoice() reads -1 until a button is pressed.
void ShowSexChoice(std::monostate)
{
    sexChoice = -1;
    auto* tasks = F4SE::GetTaskInterface();
    if (!tasks) {
        sexChoice = 0;
        return;
    }
    tasks->AddUITask([] {
        auto* manager = RE::MessageMenuManager::GetSingleton();
        if (!manager) {
            sexChoice = 0;
            return;
        }
        manager->Create("", "Play as", new SexChoiceCallback, RE::WARNING_TYPES::kDefault, "Male", "Female");
    });
}

std::int32_t SexChoice(std::monostate)
{
    return sexChoice;
}

void ChangeSexNative(std::monostate, std::int32_t sex)
{
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([sex] {
        auto* ui = RE::UI::GetSingleton();
        const auto menu = ui ? ui->GetMenu("LooksMenu") : nullptr;
        if (!menu || !ChangeLooksMenuSex(*menu, static_cast<std::uint32_t>(sex)))
            spdlog::warn("alternate start: sex change to {} needs LooksMenu open in character creation", sex);
    });
}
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
    vm->BindNativeMethod(kScript, "FindQuest", FindQuest);
    vm->BindNativeMethod(kScript, "FindLoadDoor", FindLoadDoor);
    vm->BindNativeMethod(kScript, "ShowSexChoice", ShowSexChoice);
    vm->BindNativeMethod(kScript, "SexChoice", SexChoice);
    vm->BindNativeMethod(kScript, "ChangeSex", ChangeSexNative);
    return true;
}
}

void SuppressStartGameQuests(std::string_view id, std::string_view plugin, std::initializer_list<std::string_view> editorIDs)
{
    Suppression entry{std::string{id}, std::string{plugin}, {}};
    for (const auto editorID : editorIDs) entry.editorIDs.emplace_back(editorID);
    const std::scoped_lock lock(registryMutex);
    suppressions.push_back(std::move(entry));
}

// Main thread (F4SE messages): restores the flags cleared for the previous selection, then clears the selected
// start's. Quests already started in a save are unaffected; the flag only gates the new-game start.
void ApplySuppression()
{
    const auto selected = Selected();
    const std::scoped_lock lock(registryMutex);
    for (auto* quest : suppressedQuests) quest->data.flags |= kStartGameEnabled;
    suppressedQuests.clear();
    for (const auto& entry : suppressions) {
        if (entry.id != selected) continue;
        for (const auto& editorID : entry.editorIDs) {
            auto* quest = LookupQuest(entry.plugin, editorID);
            if (!quest || !(quest->data.flags & kStartGameEnabled)) continue;
            quest->data.flags &= ~kStartGameEnabled;
            suppressedQuests.push_back(quest);
            spdlog::info("alternate start: {} replaces {} ({}); it will not start with a new game", selected, editorID,
                         entry.plugin);
        }
    }
}

bool ChangeLooksMenuSex(RE::IMenu& looksMenu, std::uint32_t sex)
{
    const REL::Relocation<void**> utils{ids::CharacterCreation::ChargenUtils};
    auto* chargen = utils.get()[0];
    if (!chargen || utils.get()[1]) return false;
    const REL::Relocation<void (*)(void*, std::uint32_t)> change{ids::CharacterCreation::ChangeSex};
    const REL::Relocation<void (*)(RE::IMenu*)> regions{ids::CharacterCreation::InitializeBoneRegions};
    change(chargen, sex);
    regions(&looksMenu);
    spdlog::info("alternate start: character sex changed to {}", sex);
    return true;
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
