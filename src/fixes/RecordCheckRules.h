#pragma once

#include <algorithm>
#include <cstdint>
#include <span>

// The game turns the record numbers of a plugin into pointers while it loads and does not check what they point to. Record
// kinds are the numbers of RE::ENUM_FORM_ID.
namespace fusionfixes::recordcheck {
    // What an attach point holds whose keyword is missing or is not an attach point.
    inline constexpr std::uint16_t kUnknownPoint = 0xFFFF;

    inline constexpr std::uint8_t kArmor = 0x1D;
    inline constexpr std::uint8_t kWeapon = 0x2B;
    inline constexpr std::uint8_t kNpc = 0x2D;
    inline constexpr std::uint8_t kLeveledItem = 0x38;
    inline constexpr std::uint8_t kAnyRecord = 0xFF;

    // The points without the unknown ones, in their old order; returns how many are left.
    inline std::uint32_t KeepKnown(std::span<std::uint16_t> a_points)
    {
        return static_cast<std::uint32_t>(std::ranges::remove(a_points, kUnknownPoint).begin() - a_points.begin());
    }

    // The kind of record that property a_property of an attachment for a_target must name, 0 if its value is not a record. Damage
    // types and actor values are left out: they pair a record number with a value and the game looks the number up itself.
    constexpr std::uint8_t RecordKind(std::uint8_t a_target, std::uint32_t a_property)
    {
        if (a_target == kWeapon) {
            if ((a_property >= 52 && a_property <= 58) || a_property == 91)
                return 0x84;  // sounds
            switch (a_property) {
            case 31: return 0x04;  // keywords
            case 32: return 0x8D;  // aim model
            case 60:
            case 63: return 0x68;  // impact data, also of the bash
            case 61: return 0x2C;  // ammo
            case 62: return 0x19;  // critical effect
            case 64: return 0x66;  // bash material
            case 65: return 0x18;  // enchantments
            case 67: return 0x92;  // zoom data
            case 69: return 0x5D;  // zoom image space
            case 73: return 0x7C;  // equip slot
            case 75: return kLeveledItem;  // ammo list for NPCs
            case 80: return 0x33;  // projectile
            case 89: return 0x91;  // material swaps
            default: return 0;
            }
        }
        if (a_target == kArmor) {
            switch (a_property) {
            case 0: return 0x18;
            case 1: return 0x68;
            case 2: return 0x66;
            case 3: return 0x04;
            case 13: return 0x91;
            default: return 0;
            }
        }
        if (a_target == kNpc) {
            switch (a_property) {
            case 0: return 0x04;
            case 1: return kAnyRecord;  // forced inventory: the game checks the kind of this one
            case 3: return 0x18;
            case 5: return 0x91;
            default: return 0;
            }
        }
        return 0;
    }

    constexpr bool Fits(std::uint8_t a_expected, std::uint8_t a_kind)
    {
        // The three kinds TESLeveledList::GetFormAsLeveledList takes.
        if (a_expected == kLeveledItem)
            return a_kind == kLeveledItem || a_kind == 0x2E || a_kind == 0x55;
        return a_expected == kAnyRecord || a_expected == a_kind;
    }
}
