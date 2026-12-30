#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>

namespace fusionfixes::safesaves {
    // kUnknown: not a layout this knows, or the file cannot be read. The game then goes on as without the fix.
    enum class State { kWhole, kCutOff, kUnknown };

    // The table of places the game writes last, by seeking back to the 100 empty bytes it left for it.
    struct Places {
        std::uint32_t formIDs;
        std::uint32_t history;
        std::uint32_t globals1;
        std::uint32_t globals2;
        std::uint32_t forms;
        std::uint32_t globals3;
        std::uint32_t globals1Count;
        std::uint32_t globals2Count;
        std::uint32_t globals3Count;
        std::uint32_t formCount;
        std::array<std::uint32_t, 15> unused;
    };
    static_assert(sizeof(Places) == 100);

    struct Checked {
        State state;
        Places places;
    };

    // a_read(offset, destination, size) -> bool; false also where the file ends.
    template <class T, class Read>
    std::optional<T> Get(const Read& a_read, std::uint64_t a_offset)
    {
        T value{};
        if (!a_read(a_offset, &value, sizeof(value)))
            return std::nullopt;
        return value;
    }

    // Where the table starts, read in the order the game reads it. Empty: the file ends before it.
    template <class Read>
    std::optional<std::uint64_t> PlacesOffset(const Read& a_read, std::uint64_t a_header, bool& a_known)
    {
        // Save number; name; level; location, play time and race; sex, two floats and the save time.
        auto at = std::uint64_t{ 16 + 4 + 4 };
        const auto skipString = [&] {
            const auto length = Get<std::uint16_t>(a_read, at);
            at += 2 + length.value_or(0);
            return length.has_value();
        };
        if (!skipString()) return std::nullopt;
        at += 4;
        if (!skipString() || !skipString() || !skipString()) return std::nullopt;
        at += 2 + 4 + 4 + 8;
        const auto width = Get<std::uint32_t>(a_read, at);
        const auto height = Get<std::uint32_t>(a_read, at + 4);
        if (!width || !height) return std::nullopt;
        at += 8;
        constexpr std::uint32_t kMostPixels = 16384;
        if (at != 16 + a_header || *width > kMostPixels || *height > kMostPixels) {
            a_known = false;
            return std::nullopt;
        }
        // The picture, a version byte, the game's version, the list of plugins with its size.
        at += std::uint64_t{ *width } * *height * 4 + 1;
        if (!skipString()) return std::nullopt;
        const auto plugins = Get<std::uint32_t>(a_read, at);
        if (!plugins) return std::nullopt;
        return at + 4 + *plugins;
    }

    // Cut off: the game cannot find the list of form ids and reads something else as its length, up to 1.6 billion ids. A file
    // that ends later than that list is left to the game.
    template <class Read>
    Checked Check(const Read& a_read, std::uint64_t a_size)
    {
        constexpr std::string_view kMagic = "FO4_SAVEGAME";
        // The only version the layout was compared on.
        constexpr std::uint32_t kVersion = 15;
        std::array<char, kMagic.size()> magic{};
        if (!a_read(0, magic.data(), magic.size()) || std::string_view{ magic.data(), magic.size() } != kMagic)
            return { State::kUnknown, {} };
        const auto header = Get<std::uint32_t>(a_read, 12);
        const auto version = Get<std::uint32_t>(a_read, 16);
        if (!header || !version || *version != kVersion)
            return { State::kUnknown, {} };

        bool known = true;
        const auto offset = PlacesOffset(a_read, *header, known);
        if (!known)
            return { State::kUnknown, {} };
        const auto places = offset ? Get<Places>(a_read, *offset) : std::nullopt;
        if (!places)
            return { State::kCutOff, {} };
        const auto count = places->formIDs < *offset + sizeof(Places) ? std::nullopt : Get<std::uint32_t>(a_read, places->formIDs);
        // A new game's first save already names thousands of forms; none means the end of the file never reached the disk.
        if (!count || !*count || *count > (a_size - places->formIDs - 4) / 4)
            return { State::kCutOff, *places };
        return { State::kWhole, *places };
    }

    // The game writes FFFF in place of its scripts when they did not stop for the save, and refuses that save when it loads it.
    template <class Read>
    bool ScriptsMissing(const Read& a_read, const Places& a_places)
    {
        constexpr std::uint32_t kScripts = 1001;
        std::uint64_t at = a_places.globals3;
        for (std::uint32_t i = 0; i < a_places.globals3Count && at < a_places.formIDs; ++i) {
            const auto head = Get<std::array<std::uint32_t, 2>>(a_read, at);
            if (!head)
                return false;
            if ((*head)[0] == kScripts)
                return (*head)[1] >= 2 && Get<std::uint16_t>(a_read, at + 8) == std::uint16_t{ 0xFFFF };
            at += 8 + std::uint64_t{ (*head)[1] };
        }
        return false;
    }

    // Windows errors after which data it had accepted is not on the disk. Other answers, such as from a drive that does not
    // know the request, say nothing about the save.
    constexpr bool LostData(std::uint32_t a_error)
    {
        switch (a_error) {
        case 21:    // ERROR_NOT_READY
        case 23:    // ERROR_CRC
        case 29:    // ERROR_WRITE_FAULT
        case 39:    // ERROR_HANDLE_DISK_FULL
        case 55:    // ERROR_DEV_NOT_EXIST
        case 64:    // ERROR_NETNAME_DELETED
        case 112:   // ERROR_DISK_FULL
        case 433:   // ERROR_NO_SUCH_DEVICE
        case 1006:  // ERROR_FILE_INVALID
        case 1117:  // ERROR_IO_DEVICE
        case 1167:  // ERROR_DEVICE_NOT_CONNECTED
            return true;
        default:
            return false;
        }
    }

    // F4SE puts its extension behind the name as given, the game its own only where it is missing: "save x.fos" makes x.fos and
    // x.fos.f4se.
    inline std::string CoSavePath(std::string_view a_path, std::string_view a_name)
    {
        const auto named = a_name.size() >= 4 && _stricmp(std::string{ a_name.substr(a_name.size() - 4) }.c_str(), ".fos") == 0;
        return std::string{ named ? a_path : a_path.substr(0, a_path.size() - 4) } + ".f4se";
    }

    // Where a_after has one element more than a_before and the rest is the same; empty for any other difference.
    template <class Before, class After>
    std::optional<std::size_t> OnlyNew(const Before& a_before, const After& a_after)
    {
        const std::size_t old = a_before.size();
        if (a_after.size() != old + 1)
            return std::nullopt;
        std::size_t added = 0;
        while (added < old && a_before[added] == a_after[added])
            ++added;
        for (auto i = added; i < old; ++i)
            if (a_before[i] != a_after[i + 1])
                return std::nullopt;
        return added;
    }
}
