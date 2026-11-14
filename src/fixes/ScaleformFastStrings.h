#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string_view>

namespace fusionfixes::faststrings
{
    inline bool PlainAscii(std::string_view a_text)
    {
        return std::all_of(a_text.begin(), a_text.end(), [](unsigned char c) { return c > 0 && c < 0x80; });
    }

    inline std::optional<std::uint32_t> Length(std::string_view a_text)
    {
        if (!PlainAscii(a_text) || a_text.size() > std::numeric_limits<std::uint32_t>::max())
            return std::nullopt;
        return static_cast<std::uint32_t>(a_text.size());
    }

    inline std::optional<std::uint32_t> CharAt(std::string_view a_text, int a_index)
    {
        if (a_index < 0 || static_cast<std::size_t>(a_index) >= a_text.size() || !PlainAscii(a_text.substr(0, a_index + 1ull)))
            return std::nullopt;
        return static_cast<unsigned char>(a_text[a_index]);
    }

    inline std::optional<std::string_view> Substring(std::string_view a_text, int a_first, int a_last)
    {
        if (a_first == a_last)
            return a_text.substr(0, 0);
        if (a_first < 0 || a_last < a_first || static_cast<std::size_t>(a_first) > a_text.size())
            return std::nullopt;
        const auto end = std::min<std::size_t>(a_last, a_text.size());
        if (!PlainAscii(a_text.substr(0, end)))
            return std::nullopt;
        return a_text.substr(a_first, end - a_first);
    }

    inline std::optional<int> IndexOf(std::string_view a_text, std::string_view a_needle, int a_start)
    {
        if (!PlainAscii(a_text) || !PlainAscii(a_needle) || a_text.size() > std::numeric_limits<int>::max())
            return std::nullopt;
        // Scaleform returns zero for an empty needle before converting or applying the start argument.
        if (a_needle.empty())
            return 0;
        const auto found = a_text.find(a_needle, static_cast<std::size_t>(std::max(0, a_start)));
        return found == std::string_view::npos ? -1 : static_cast<int>(found);
    }

    inline constexpr auto kLength = std::to_array<std::uint8_t>({ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x83, 0xEC, 0x20 });
    inline constexpr auto kChar = std::to_array<std::uint8_t>({ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x01, 0x8B, 0xDA });
    inline constexpr auto kSubstringOg = std::to_array<std::uint8_t>({ 0x40, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20 });
    inline constexpr auto kSubstringAe = std::to_array<std::uint8_t>({ 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20 });
    inline constexpr auto kIndex = std::to_array<std::uint8_t>({ 0x48, 0x89, 0x5C, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20, 0x55, 0x48, 0x8B, 0xEC, 0x48, 0x83, 0xEC, 0x70 });

    inline std::array<std::span<const std::uint8_t>, 4> EntryBytes(bool a_og)
    {
        return { kLength, kChar, a_og ? std::span<const std::uint8_t>(kSubstringOg) : kSubstringAe, kIndex };
    }

    void Install(bool a_enabled);
}
