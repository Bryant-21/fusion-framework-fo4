#include "fusionframework/Game.h"
#include "fusionframework/Translations.h"
#include "fusionframework/PapyrusCompat.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Config.h"
#include "fusionframework/FileSize.h"
#include "fusionframework/FormLookup.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/InputHandlers.h"
#include "fusionframework/Paths.h"
#include "fusionframework/PlayerUpdate.h"
#include "fusionui/fo4/MenuRefs.h"
#include "FrameworkToml.h"
#include "GameIDs.h"

#include <atomic>
#include <intrin.h>
#include <map>
#include <mutex>
#include <vector>

namespace fusionframework::alternatestart {
namespace {
constexpr auto kScript = "FusionFramework:AlternateStart";
constexpr std::uint16_t kStartGameEnabled = 1 << 0;

struct Suppression {
    std::string id, plugin;
    std::vector<std::string> editorIDs;
};
std::vector<Suppression> suppressions;
std::vector<RE::TESQuest*> suppressedQuests;
std::atomic_int sexChoice{-1};
std::mutex stepMutex;
std::map<std::string, CharacterStep, std::less<>> characterSteps;
std::atomic_bool stepPending{};
std::mutex introMutex;
std::map<std::string, std::string, std::less<>> introVideos;

using BinkOpen = void* (*)(const char*, std::uint32_t);
BinkOpen originalBinkOpen{};
using BinkSetSoundTrack = void (*)(std::uint32_t, std::uint32_t*);
BinkSetSoundTrack setSoundTrack{};
using BinkSetVolume = void (*)(void*, std::uint32_t, std::int32_t);
BinkSetVolume originalSetVolume{};
std::atomic<void*> legacyMovie{};
constexpr std::size_t kGetTranslation = 0x0D;
using GetTranslation = void (*)(const RE::TESCameraState*, RE::NiPoint3&);
std::atomic<GetTranslation> originalGetTranslation{};
std::atomic<float> viewDrop{};
std::atomic<float> viewShiftX{};
std::atomic<float> viewShiftY{};

std::optional<std::string> IntroVideo(std::string_view id)
{
    const std::scoped_lock lock(introMutex);
    const auto found = introVideos.find(id);
    return found == introVideos.end() ? std::nullopt : std::optional{found->second};
}

// PlayBinkMenu closes only on its movie's end event, which a movie that never opened does not send. It pauses the game, so
// MQ101 and the start's timers would wait on it forever.
void* SkipIntro()
{
    if (auto* queue = RE::UIMessageQueue::GetSingleton())
        queue->AddMessage(RE::BSFixedString(RE::PlayBinkMenu::MENU_NAME), RE::UI_MESSAGE_TYPE::kHide);
    return nullptr;
}

// Fallout 4 plays the audio track of its language (1-5); Fallout 3 and New Vegas videos have one track, 0.
void* OpenMovie(const char* path, std::uint32_t flags)
{
    const bool legacy = path && IsLegacyVideo(path);
    if (std::uint32_t track = 0; legacy && setSoundTrack) setSoundTrack(1, &track);
    auto* movie = originalBinkOpen(path, flags);
    if (legacy) legacyMovie = movie;
    else if (auto* reused = movie) legacyMovie.compare_exchange_strong(reused, nullptr);
    return movie;
}

void SetVolumeHook(void* movie, std::uint32_t track, std::int32_t volume)
{
    originalSetVolume(movie, movie && movie == legacyMovie ? 0 : track, volume);
}

// A script that disables the player's controls before its movie (New Vegas' opening) also disables the movie's skip key:
// the engine marks the event disabled and PlayBinkMenu never sees its name. Text entry means a Fusion window has the keys.
class MovieSkip final : public RE::BSInputEventUser {
public:
    bool ShouldHandleEvent(const RE::InputEvent* event) override
    {
        const auto* button = event ? event->As<RE::ButtonEvent>() : nullptr;
        if (!button || !button->disabled || button->strUserEvent != "YButton") return false;
        const auto* map = RE::ControlMap::GetSingleton();
        if (fusionui::fo4::menurefs::IsOpen<RE::PlayBinkMenu>() && map && !map->byTextEntryCount)
            const_cast<RE::ButtonEvent*>(button)->disabled = false;
        return false;
    }
};
MovieSkip movieSkip;

// Tales hooks the same export with its own MinHook for tales.vault76; the two detours chain.
void* BinkOpenHook(const char* path, std::uint32_t flags)
{
    if (path && IsNewGameIntro(path)) {
        const auto selected = Selected();
        if (const auto video = IntroVideo(selected)) {
            if (video->empty()) {
                spdlog::info("alternate start: {} skips Fallout 4's intro", selected);
                return SkipIntro();
            }
            const auto target = ReplacedIntroPath(path, *video);
            if (auto* movie = OpenMovie(target.c_str(), flags)) {
                spdlog::info("alternate start: {} plays {} as the intro", selected, target);
                return movie;
            }
            spdlog::error("alternate start: {} did not open; Fallout 4's intro is skipped", target);
            return SkipIntro();
        }
    }
    return OpenMovie(path, flags);
}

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

class SexChoiceCallback final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t button) override { sexChoice = button == 1 ? 1 : 0; }
};

class DismissCallback final : public RE::IMessageBoxCallback {
public:
    void operator()(std::uint8_t) override {}
};

// SexChoice() reads -1 until a button is pressed.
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
        manager->Create("", fusionframework::translations::Text("Play as").c_str(), new SexChoiceCallback, RE::WARNING_TYPES::kDefault, fusionframework::translations::Text("Male").c_str(), fusionframework::translations::Text("Female").c_str());
    });
}

std::int32_t SexChoice(std::monostate)
{
    return sexChoice;
}

void ChangeSexNative(std::monostate, std::int32_t sex)
{
    if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddUITask([sex] {
        const auto menu = fusionui::fo4::menurefs::Get("LooksMenu");
        if (!menu || !ChangeLooksMenuSex(*menu, static_cast<std::uint32_t>(sex)))
            spdlog::warn("alternate start: sex change to {} needs LooksMenu open in character creation", sex);
    });
}
constexpr unsigned char kShipped[] = {
#include "FusionFramework.toml.h"
};

std::mutex registryMutex;
std::map<std::string, std::string, std::less<>> registry;
std::map<std::string, std::string, std::less<>> startMods;   // start id -> the name of the DLL that registered it
std::map<std::string, std::string, std::less<>> switchedOff; // start id -> SwitchedOffPlugin, from CheckSelection on

std::string ModuleName(void* address)
{
    HMODULE module{};
    wchar_t path[MAX_PATH]{};
    if (!::GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                              static_cast<const wchar_t*>(address), &module) ||
        !::GetModuleFileNameW(module, path, MAX_PATH))
        return {};
    return std::filesystem::path{path}.stem().string();
}

// A start is a script: the framework's come with FusionFramework.esl, the start's own quest with its mod's plugin, which
// has the DLL's name. With one of them off, only the intro would change and Fallout 4's opening would follow it.
std::string SwitchedOffPlugin(const std::string& mod)
{
    if (!files::Size("Scripts\\FusionFramework\\AlternateStartQuest.pex")) return "FusionFramework.esl";
    for (const auto* extension : {".esp", ".esm", ".esl"}) {
        const auto plugin = mod + extension;
        std::error_code error;
        if (std::filesystem::exists(paths::GameRoot() / "Data" / plugin, error)) return forms::LoadedFile(plugin) ? "" : plugin;
    }
    return {};
}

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

constexpr std::uint32_t kMQ101 = 0x01ED86;
constexpr std::uint32_t kMirrorScene = 0x0A7D3C;
constexpr std::uint32_t kBathroomTap = 0x1EB9AA;
constexpr std::uint32_t kFaceGenSinkAlias = 79;
constexpr std::uint16_t kLeftMirrorStage = 10;
constexpr std::uint32_t kSceneActive = 1u << 0;
constexpr std::uint32_t kSceneChanged = 1u << 31;
constexpr float kMirrorWait = 2.0f;
constexpr float kTakeOverWait = 15.0f;  // a start that runs is done with MQ101 by then
std::atomic_bool startAsked{};          // the selected start's own script has asked whether it is its turn
bool atMirror{};
float mirrorWait{};
float stuck{};

bool IsSelectedNative(std::monostate, RE::BSFixedString id)
{
    if (!IsSelected(id.c_str())) return false;
    startAsked = true;
    return true;
}

void ShowNotBegun(const std::string& id)
{
    spdlog::error("alternate start: {} did not begin, its scripts did not run; Fallout 4's own start goes on", id);
    auto label = id;
    {
        const std::scoped_lock lock(registryMutex);
        if (const auto found = registry.find(id); found != registry.end()) label = found->second;
    }
    using namespace fusionframework::translations;
    F4SE::GetTaskInterface()->AddUITask([text = Format("The start you chose, \"{}\", did not begin: its scripts are missing. The game goes on with Fallout 4's own start.", Text(label))] {
        if (auto* manager = RE::MessageMenuManager::GetSingleton())
            manager->Create("", text.c_str(), new DismissCallback, RE::WARNING_TYPES::kDefault, Text("OK").c_str());
    });
}

// MQ101 seats the player at the bathroom sink right after the intro and starts its mirror scene, which brings the spouse and
// opens the character menu. The game does neither while the player is in combat, and it never tries again. With converted games
// installed an actor far away can hold the player as its enemy from the first moment of a new game.
void HelpMirrorScene(RE::PlayerCharacter* player, float delta)
{
    if (!atMirror) return;
    auto* quest = RE::TESForm::GetFormByID<RE::TESQuest>(kMQ101);
    auto* scene = RE::TESForm::GetFormByID<RE::BGSScene>(kMirrorScene);
    auto* tap = RE::TESForm::GetFormByID<RE::TESObjectREFR>(kBathroomTap);
    if (!quest || !scene || !tap) return;
    if (quest->currentStage >= kLeftMirrorStage) {
        atMirror = false;
        return;
    }
    if (player->IsInCombat()) {
        static const REL::Relocation<void (*)(RE::ProcessLists*, RE::Actor*, bool)> stopCombat{ids::Player::StopCombatAndAlarmOnActor};
        spdlog::info("alternate start: somebody fights the player at the start of the new game; ending the fight");
        stopCombat(RE::ProcessLists::GetSingleton(), player, false);
    }
    // MQ101 turns the tap on once it has tried to seat the player.
    if (tap->IsDisabled()) return;
    if (mirrorWait == 0.0f) {
        const auto id = Selected();
        const bool takesOver = id != kVanilla && startAsked;
        mirrorWait = takesOver ? kTakeOverWait : kMirrorWait;
        if (id != kVanilla && !takesOver) ShowNotBegun(id);
    }
    const bool stageRuns = (quest->data.flags & static_cast<std::uint16_t>(RE::QuestFlag::kStageWait)) != 0;
    const bool seated = player->currentProcess && player->DoGetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal;
    const bool plays = (scene->niFlags.flags & kSceneActive) != 0;
    if (stageRuns || !player->Get3D() || (seated && plays)) {
        stuck = 0.0f;
        return;
    }
    if ((stuck += delta) < mirrorWait) return;
    stuck = 0.0f;
    if (!seated) {
        spdlog::info("alternate start: the player is not at the mirror; seating them again");
        if (const auto sink = quest->GetAliasedRef(kFaceGenSinkAlias).get()) sink->ActivateRef(player, nullptr, 1, true, true, false);
        return;
    }
    // What Scene.Start does.
    spdlog::info("alternate start: the mirror scene does not play; starting it again");
    scene->AddChange(kSceneChanged);
    scene->niFlags.flags |= kSceneActive;
}

// UI thread.
bool ShowCharacterStepNative(std::monostate, RE::BSFixedString id)
{
    CharacterStep open{};
    {
        const std::scoped_lock lock(stepMutex);
        if (const auto found = characterSteps.find(std::string_view{id.c_str()}); found != characterSteps.end())
            open = found->second;
    }
    auto* tasks = F4SE::GetTaskInterface();
    if (!open || !tasks) return false;
    stepPending = true;
    tasks->AddUITask([open, start = std::string{id.c_str()}] { open(start); });
    spdlog::info("alternate start: character step for {} opened", id.c_str());
    return true;
}

bool CharacterStepDone(std::monostate)
{
    return !stepPending;
}

void LoweredTranslation(const RE::TESCameraState* state, RE::NiPoint3& translation)
{
    originalGetTranslation.load()(state, translation);
    translation.x += viewShiftX;
    translation.y += viewShiftY;
    translation.z -= viewDrop;
}

void LowerViewNative(std::monostate, float units)
{
    auto* camera = RE::PlayerCamera::GetSingleton();
    const auto state = camera ? camera->cameraStates[RE::CameraStates::kFirstPerson].get() : nullptr;
    if (!state) return;
    viewDrop = units;
    const auto table = *reinterpret_cast<std::uintptr_t*>(state);
    const auto current = reinterpret_cast<GetTranslation*>(table)[kGetTranslation];
    GetTranslation none{};
    // The original goes in first: the camera can call the slot as soon as it is written.
    if (units != 0.0f && originalGetTranslation.compare_exchange_strong(none, current))
        REL::Relocation<std::uintptr_t>{table}.write_vfunc(kGetTranslation, LoweredTranslation);
}

// Along the player's heading, so looking around does not swing the view.
void MoveViewBackNative(std::monostate, float units)
{
    const auto* player = RE::PlayerCharacter::GetSingleton();
    const float heading = player ? player->data.angle.z : 0.0f;
    viewShiftX = -units * std::sin(heading);
    viewShiftY = -units * std::cos(heading);
}

bool Bind(RE::BSScript::IVirtualMachine* vm)
{
    vm->BindNativeMethod(kScript, "Selected", SelectedNative);
    vm->BindNativeMethod(kScript, "IsSelected", IsSelectedNative);
    vm->BindNativeMethod(kScript, "ShowSexChoice", ShowSexChoice);
    vm->BindNativeMethod(kScript, "SexChoice", SexChoice);
    vm->BindNativeMethod(kScript, "ChangeSex", ChangeSexNative);
    vm->BindNativeMethod(kScript, "ShowCharacterStep", ShowCharacterStepNative);
    vm->BindNativeMethod(kScript, "CharacterStepDone", CharacterStepDone);
    vm->BindNativeMethod(kScript, "LowerView", LowerViewNative);
    vm->BindNativeMethod(kScript, "MoveViewBack", MoveViewBackNative);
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

void ReplaceIntro(std::string_view id, std::string_view video)
{
    if (id == kVanilla || !IsValidId(id)) {
        spdlog::error("alternate start: intro for invalid start id '{}' not registered", id);
        return;
    }
    const std::scoped_lock lock(introMutex);
    introVideos.insert_or_assign(std::string{id}, std::string{video});
}

// The start is read again at each BinkOpen, so a selection changed in the settings applies to the next new game.
void InstallIntroRoute()
{
    {
        const std::scoped_lock lock(introMutex);
        if (introVideos.empty() || originalBinkOpen) return;
    }
    auto* module = ::GetModuleHandleW(L"bink2w64.dll");
    const auto target = module ? reinterpret_cast<std::uintptr_t>(::GetProcAddress(module, "BinkOpen")) : 0;
    if (!target || !hooks::Install({target, reinterpret_cast<void*>(BinkOpenHook), reinterpret_cast<void**>(&originalBinkOpen)},
                                   "alternate start intro"))
        spdlog::error("alternate start: BinkOpen not hooked; Fallout 4's intro plays under every start");
    setSoundTrack = module ? reinterpret_cast<BinkSetSoundTrack>(::GetProcAddress(module, "BinkSetSoundTrack")) : nullptr;
    const auto volume = module ? reinterpret_cast<std::uintptr_t>(::GetProcAddress(module, "BinkSetVolume")) : 0;
    if (!volume || !hooks::Install({volume, reinterpret_cast<void*>(SetVolumeHook), reinterpret_cast<void**>(&originalSetVolume)},
                                   "legacy video volume"))
        spdlog::warn("alternate start: BinkSetVolume not hooked; converted videos ignore the volume settings");
    input::Register(&movieSkip);
}

void WatchMirror(bool newGame)
{
    static std::once_flag once;
    std::call_once(once, [] { player::OnUpdate(0, &HelpMirrorScene); });
    atMirror = newGame;
    startAsked = false;
    mirrorWait = 0.0f;
    stuck = 0.0f;
}

// Main thread (F4SE messages). Quests already started in a save are unaffected. The flag only gates the new-game start.
void ApplySuppression()
{
    viewDrop = 0.0f;
    viewShiftX = 0.0f;
    viewShiftY = 0.0f;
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
    const REL::Relocation<void**> utils{RE::ID::BGSChargenUtils::Instances};
    auto* chargen = utils.get()[0];
    if (!chargen || utils.get()[1]) return false;
    const REL::Relocation<void (*)(void*, std::uint32_t)> change{ids::CharacterCreation::ChangeSex};
    const REL::Relocation<void (*)(RE::IMenu*)> regions{RE::ID::LooksMenu::LoadCharacterParameters};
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
    startMods.insert_or_assign(std::string{id}, ModuleName(_ReturnAddress()));
    spdlog::info("alternate start: registered {} ({})", id, label);
}

std::vector<StartChoice> Registered()
{
    const std::scoped_lock lock(registryMutex);
    std::vector<StartChoice> starts;
    for (const auto& [id, label] : registry) starts.push_back({id, label});
    return starts;
}

void RegisterCharacterStep(std::string_view id, CharacterStep open)
{
    if (!IsValidId(id) || id == kVanilla || !open) {
        spdlog::error("alternate start: character step for '{}' not registered", id);
        return;
    }
    const std::scoped_lock lock(stepMutex);
    characterSteps.insert_or_assign(std::string{id}, open);
    spdlog::info("alternate start: character step registered for {}", id);
}

void FinishCharacterStep()
{
    stepPending = false;
}

std::string Chosen()
{
    return ParseStart(Store().LoadShared()->GetString("AlternateStart", "sStart", std::string{kVanilla}));
}

std::string SwitchedOff(std::string_view id)
{
    const std::scoped_lock lock(registryMutex);
    const auto found = switchedOff.find(id);
    return found == switchedOff.end() ? std::string{} : found->second;
}

std::string Selected()
{
    auto id = Chosen();
    return SwitchedOff(id).empty() ? id : std::string{kVanilla};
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
    for (const auto& [id, mod] : startMods)
        if (auto plugin = SwitchedOffPlugin(mod); !plugin.empty()) {
            spdlog::warn("alternate start: {} cannot run, {} is not active", id, plugin);
            switchedOff.insert_or_assign(id, std::move(plugin));
        }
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

// At the main menu, before the player starts a game that would not begin where they chose.
void ShowSwitchedOff()
{
    const auto id = Chosen();
    const auto plugin = SwitchedOff(id);
    if (plugin.empty()) return;
    std::string label;
    {
        const std::scoped_lock lock(registryMutex);
        label = registry[id];
    }
    using namespace fusionframework::translations;
    F4SE::GetTaskInterface()->AddUITask([text = Format("The start you chose, \"{}\", can't run: {} is not active. Turn it on in the plugin list of your mod manager. Until then a new game begins with Fallout 4's own start.", Text(label), plugin)] {
        if (auto* manager = RE::MessageMenuManager::GetSingleton())
            manager->Create("", text.c_str(), new DismissCallback, RE::WARNING_TYPES::kDefault, Text("OK").c_str());
    });
}

bool RegisterPapyrus()
{
    auto* papyrus = F4SE::GetPapyrusInterface();
    return papyrus && papyrus->Register(Bind);
}
}

fusionframework::config::Store& fusionframework::FrameworkToml()
{
    return alternatestart::Store();
}
