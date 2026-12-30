#pragma once

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fusionfixes::mergedscenery {
    // The key of a merged mesh file: `..._<key, 8 hex digits>_OC.NIF`. None for any other file, such as the collision file.
    inline std::optional<std::uint32_t> KeyOfFile(std::string_view a_name)
    {
        constexpr std::string_view suffix = "_oc.nif";
        constexpr std::size_t digits = 8;
        if (a_name.size() < 1 + digits + suffix.size())
            return std::nullopt;
        const auto end = a_name.substr(a_name.size() - suffix.size());
        const auto lower = [](char a_char) { return a_char >= 'A' && a_char <= 'Z' ? static_cast<char>(a_char + ('a' - 'A')) : a_char; };
        if (!std::ranges::equal(end, suffix, {}, lower))
            return std::nullopt;
        const auto number = a_name.substr(a_name.size() - suffix.size() - digits, digits);
        std::uint32_t key = 0;
        const auto [last, error] = std::from_chars(number.data(), number.data() + digits, key, 16);
        if (error != std::errc{} || last != number.data() + digits || a_name[a_name.size() - suffix.size() - digits - 1] != '_')
            return std::nullopt;
        return key;
    }

    struct Paired {
        std::vector<std::uint32_t> present;  // one key per loaded file, in the order of the files
        std::vector<std::uint32_t> missing;
    };

    // The game pairs the n-th key with the n-th file, but a file that does not exist takes no place in the list of files.
    inline Paired PairKeys(std::span<const std::uint32_t> a_keys, std::span<const std::string_view> a_files)
    {
        Paired result;
        for (const auto file : a_files) {
            const auto key = KeyOfFile(file);
            if (!key || result.present.size() == a_keys.size())
                break;
            result.present.push_back(*key);
        }
        for (const auto key : a_keys)
            if (std::ranges::find(result.present, key) == result.present.end())
                result.missing.push_back(key);
        return result;
    }

    // The game counts the shapes of all merged meshes of a cell to find their visibility ids, so the shapes behind a missing
    // mesh have none that is known. The first loaded mesh behind the first gap; `a_mesh` gives null for a missing one.
    template <class F>
    auto FirstMeshBehindGap(std::span<const std::uint32_t> a_keys, F&& a_mesh) -> decltype(a_mesh(std::uint32_t{}))
    {
        bool gap = false;
        for (const auto key : a_keys) {
            const auto mesh = a_mesh(key);
            if (mesh && gap)
                return mesh;
            gap |= !mesh;
        }
        return nullptr;
    }

    // The game's visibility id of a cell's n-th merged shape; interiors are cell 0,0.
    constexpr std::uint32_t VisibilityId(std::int32_t a_cellX, std::int32_t a_cellY, std::uint32_t a_index)
    {
        return 0xFD000000u | (static_cast<std::uint32_t>(a_cellX) & 31) << 19 | (static_cast<std::uint32_t>(a_cellY) & 31) << 14 | (a_index & 0x3FFF);
    }

    // What is wrong with a visibility file, or null. The game takes one that was cut short and reads past its end.
    inline const char* VisibilityFileFault(std::span<const std::uint8_t> a_file)
    {
        std::uint32_t header[3]{};  // library and version, checksum, size
        if (a_file.size() < sizeof(header))
            return "it is empty or cut short";
        std::memcpy(header, a_file.data(), sizeof(header));
        if (header[0] != 0xD6000012)
            return "it is damaged or made for another version of the game";
        if (header[2] > a_file.size())
            return "it is cut short";
        return nullptr;
    }
}
