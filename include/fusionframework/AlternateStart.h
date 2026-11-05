#pragma once
// The one new-game start for every B21 mod. The player picks it once, in FusionFramework.toml
// ([AlternateStart] sStart), so two mods can never both take over a new game. Each mod registers the starts it
// provides and runs only when IsSelected(its id). The pure parsing below has no engine types (doctested).
#include <string>
#include <string_view>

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

// FusionFramework.dll. Any thread, from plugin load on: declares a start this mod provides (logged; at
// kGameDataReady the DLL warns once when the selected start was registered by nobody). An invalid id is ignored.
void Register(std::string_view id, std::string_view label);
// [AlternateStart] sStart, parsed by ParseStart. Read on each call: an edit applies to the next new game.
std::string Selected();
bool IsSelected(std::string_view id);
}
