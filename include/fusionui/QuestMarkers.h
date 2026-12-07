#pragma once
#include "fusionui/modern/Theme.h"

// Quest and pet marker icons, one set per game style, shared by the HUD and the map. The fo76 look draws
// fusionui/fo76/Markers.h instead.
namespace fusionui::quest_markers {
    using modern::theme::Family;

    enum class Mark { None, Main, Side, MainDoor, SideDoor, Person, Shared, Pet };

    constexpr Mark Quest(bool main, bool door) { return door ? (main ? Mark::MainDoor : Mark::SideDoor) : main ? Mark::Main : Mark::Side; }

    // The icon's key, empty for None and for the looks without a set of their own.
    constexpr std::string_view Key(Family family, Mark mark) {
        constexpr std::string_view keys[4][8]{
            {"", "fo4.mark.main", "fo4.mark.side", "fo4.mark.door.main", "fo4.mark.door.side", "fo4.mark.person", "fo4.mark.shared", "fo4.mark.pet"},
            {"", "skyrim.mark.main", "skyrim.mark.side", "skyrim.mark.door.main", "skyrim.mark.door.side", "skyrim.mark.person", "skyrim.mark.shared", "skyrim.mark.pet"},
            {"", "starfield.mark.main", "starfield.mark.side", "starfield.mark.door.main", "starfield.mark.door.side", "starfield.mark.person", "starfield.mark.shared", "starfield.mark.pet"},
            {"", "fnv.mark.main", "fnv.mark.side", "fnv.mark.door.main", "fnv.mark.door.side", "fnv.mark.person", "fnv.mark.shared", "fnv.mark.pet"}};
        const auto i = static_cast<std::size_t>(mark);
        switch (family) {
        case Family::Fallout4: return keys[0][i];
        case Family::Skyrim: return keys[1][i];
        case Family::Starfield: return keys[2][i];
        case Family::Fallout3:
        case Family::NewVegas: return keys[3][i];
        default: return {};
        }
    }

    // Beside a quest's title, where fo4's stems would read as a stray letter.
    constexpr std::string_view ListKey(Family family, bool main) {
        if (family == Family::Fallout4) return main ? "fo4.mark.list.main" : "fo4.mark.list.side";
        return Key(family, Quest(main, false));
    }
}
