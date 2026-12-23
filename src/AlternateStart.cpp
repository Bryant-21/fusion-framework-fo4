#include "fusionframework/Game.h"
#include "fusionframework/Translations.h"
#include "fusionframework/PapyrusCompat.h"
#include "fusionframework/AlternateStart.h"
#include "fusionframework/Config.h"
#include "fusionframework/Hooks.h"
#include "fusionframework/InputHandlers.h"
#include "fusionframework/Paths.h"
#include "fusionui/fo4/MenuRefs.h"
#include "FrameworkToml.h"
#include "GameIDs.h"

#include <atomic>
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

std::string Selected()
{
    return ParseStart(Store().LoadShared()->GetString("AlternateStart", "sStart", std::string{kVanilla}));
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

fusionframework::config::Store& fusionframework::FrameworkToml()
{
    return alternatestart::Store();
}
