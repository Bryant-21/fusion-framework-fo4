#pragma once
// The one new-game start for every B21 mod. The player picks it once, in FusionFramework.toml
// ([AlternateStart] sStart), so two mods can never both take over a new game. Each mod registers the starts it
// provides and runs only when IsSelected(its id). The pure parsing below has no engine types (doctested).
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace RE {
class IMenu;
}

namespace fusionframework::alternatestart {
inline constexpr std::string_view kVanilla = "vanilla";

// "vanilla", or "<mod>.<start>" ("tales.vault76"): lowercase letters, digits and '_' in dot-separated parts.
constexpr bool IsValidId(std::string_view id)
{
    if (id == kVanilla) return true;
    bool dotted{}, partEmpty{true};
    for (const char c : id) {
        if (c == '.') {
            if (partEmpty) return false;
            dotted = partEmpty = true;
        } else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_') {
            partEmpty = false;
        } else {
            return false;
        }
    }
    return dotted && !partEmpty;
}

inline std::string Normalize(std::string_view value)
{
    constexpr std::string_view space = " \t\r\n";
    const auto first = value.find_first_not_of(space);
    std::string id;
    if (first != std::string_view::npos) {
        for (const char c : value.substr(first, value.find_last_not_of(space) - first + 1))
            id += c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    }
    return id;
}

// Normalize(value), or "vanilla" when that is not a valid id, so a typo never skips MQ101.
inline std::string ParseStart(std::string_view value)
{
    auto id = Normalize(value);
    return IsValidId(id) ? id : std::string{kVanilla};
}

// Plugin names and EditorIDs compare case-insensitively, as the engine does.
constexpr bool SameName(std::string_view a, std::string_view b)
{
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}

struct Point {
    float x{}, y{}, z{};
};

inline std::optional<std::size_t> NearestWithin(std::span<const Point> points, Point target, float radius)
{
    std::optional<std::size_t> best;
    float bestDistance = radius * radius;
    for (std::size_t i = 0; i < points.size(); ++i) {
        const float dx = points[i].x - target.x, dy = points[i].y - target.y, dz = points[i].z - target.z;
        if (const float distance = dx * dx + dy * dy + dz * dz; distance <= bestDistance) {
            bestDistance = distance;
            best = i;
        }
    }
    return best;
}

struct QuestContent {
    std::size_t stages{}, objectives{}, aliases{};
};

// Which of several same-EditorID quests is the real one: BACUP keeps a merged plugin's empty leftover quest (FNV's
// CG02 stub) next to the grafted source quest with the same EditorID. The one with the most content wins; a tie
// keeps the earliest. None for no candidates.
inline std::optional<std::size_t> RichestQuest(std::span<const QuestContent> candidates)
{
    std::optional<std::size_t> best;
    std::size_t bestSize{};
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const auto size = candidates[i].stages + candidates[i].objectives + candidates[i].aliases;
        if (!best || size > bestSize) {
            best = i;
            bestSize = size;
        }
    }
    return best;
}

// Fallout 4's new-game video (MQ101 stage 0 plays "Intro.bk2"), directly in Data/Video: FNVIntro.bk2 and a converted
// game's own Video/FOLON/Intro.bk2 are not it.
constexpr bool IsNewGameIntro(std::string_view path)
{
    constexpr std::string_view name = "Intro.bk2";
    constexpr std::string_view folder = "Video";
    const auto separator = [](char c) { return c == '/' || c == '\\'; };
    if (path.size() < name.size() || !SameName(path.substr(path.size() - name.size()), name)) return false;
    auto rest = path.substr(0, path.size() - name.size());
    if (rest.empty()) return true;
    if (!separator(rest.back())) return false;
    rest.remove_suffix(1);
    if (rest.size() < folder.size() || !SameName(rest.substr(rest.size() - folder.size()), folder)) return false;
    rest.remove_suffix(folder.size());
    return rest.empty() || separator(rest.back());
}

// The path BinkOpen gets for `video` (relative to Data/Video) in place of the intro at `introPath`.
inline std::string ReplacedIntroPath(std::string_view introPath, std::string_view video)
{
    return std::string{introPath.substr(0, introPath.size() - std::string_view{"Intro.bk2"}.size())} + std::string{video};
}

constexpr bool IsLegacyVideo(std::string_view path)
{
    constexpr std::string_view folder = "B21Legacy";
    for (std::size_t at = 0; at + folder.size() < path.size(); ++at)
        if (SameName(path.substr(at, folder.size()), folder)) return true;
    return false;
}

struct StartChoice {
    std::string id, label;
};

// The rows of the Fusion Settings picker: vanilla, then the registered starts, then the saved start when no loaded
// mod registers it, so an uninstalled mod's id stays visible instead of reading as vanilla.
inline std::vector<StartChoice> StartChoices(std::span<const StartChoice> registered, std::string_view selected)
{
    std::vector<StartChoice> choices{{std::string{kVanilla}, "Vanilla (Fallout 4 intro)"}};
    choices.insert(choices.end(), registered.begin(), registered.end());
    bool known{};
    for (const auto& choice : choices) known = known || choice.id == selected;
    if (!known) choices.push_back({std::string{selected}, std::string{selected} + " (not installed)"});
    return choices;
}

// FusionFramework.dll. Any thread, from plugin load on: declares a start this mod provides (logged; at
// kGameDataReady the DLL warns once when the selected start was registered by nobody). An invalid id is ignored.
void Register(std::string_view id, std::string_view label);
// Every registered start, sorted by id.
std::vector<StartChoice> Registered();
// [AlternateStart] sStart, parsed by ParseStart. Read on each call: an edit applies to the next new game. "vanilla" while
// the chosen start cannot run: FusionFramework.esl, or the plugin named like the DLL that registered it, is not active.
std::string Selected();
bool IsSelected(std::string_view id);
// From plugin load on: start-game-enabled quests of a converted plugin (found by EditorID) that start id replaces.
// While id is selected (re-read at data load, new game and every load) they do not start with a new game, so
// their stage 0 never runs under the FO4 intro. Otherwise their flag is untouched.
void SuppressStartGameQuests(std::string_view id, std::string_view plugin, std::initializer_list<std::string_view> editorIDs);
// From plugin load on: while start id is selected, Fallout 4's new-game intro plays `video` (a path under
// Data/Video, "B21Legacy/Fallout INTRO Vsk.bk2") instead. An empty video skips the intro, for a start whose opening
// plays its own or has none. A video that does not open is skipped too (logged).
void ReplaceIntro(std::string_view id, std::string_view video);
// The source game's own character creation (FNV/FO3 tag skills and traits) for start `id`. A UI mod registers it at
// plugin load or later. SourceGameStartQuest opens it on the UI thread once the player leaves FO4's SPECIAL and
// appearance menus, and waits until the UI calls FinishCharacterStep (any thread). The last registration wins.
// With none registered, the start goes straight on.
using CharacterStep = void (*)(std::string_view id);
void RegisterCharacterStep(std::string_view id, CharacterStep open);
void FinishCharacterStep();
// UI thread, while FO4's LooksMenu is open in character creation (Game.ShowRaceMenu mode 0). Switches the edited
// character to sex (0 male, 1 female) and rebuilds the menu's bone regions. False outside character creation.
bool ChangeLooksMenuSex(RE::IMenu& looksMenu, std::uint32_t sex);
}
