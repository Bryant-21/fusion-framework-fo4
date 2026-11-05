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

// The configured value trimmed and lowercased.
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

// Index of the point closest to target within radius, or none.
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

// What a quest record carries: stages, objectives and aliases.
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

// FusionFramework.dll. Any thread, from plugin load on: declares a start this mod provides (logged; at
// kGameDataReady the DLL warns once when the selected start was registered by nobody). An invalid id is ignored.
void Register(std::string_view id, std::string_view label);
// [AlternateStart] sStart, parsed by ParseStart. Read on each call: an edit applies to the next new game.
std::string Selected();
bool IsSelected(std::string_view id);
// From plugin load on: start-game-enabled quests of a converted plugin (found by EditorID) that start id replaces.
// While id is selected (re-read at data load, new game and every load) they do not start with a new game, so
// their stage 0 never runs under the FO4 intro; otherwise their flag is untouched.
void SuppressStartGameQuests(std::string_view id, std::string_view plugin, std::initializer_list<std::string_view> editorIDs);
// UI thread, while FO4's LooksMenu is open in character creation (Game.ShowRaceMenu mode 0): switches the edited
// character to sex (0 male, 1 female) and rebuilds the menu's bone regions. False outside character creation.
bool ChangeLooksMenuSex(RE::IMenu& looksMenu, std::uint32_t sex);
}
