#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fusionfixes::longarchivelists {
    // INISettingCollection::ReadSetting reads a text into a buffer of 4,096 bytes on its stack but tells Windows that it
    // holds 1,024. Windows cuts a longer text without an error.
    inline constexpr std::uint32_t kGameSize = 1024;
    inline constexpr std::uint32_t kBufferSize = 4096;

    // Where ReadSetting passes the buffer and its size for the read of a text.
    struct Call {
        std::ptrdiff_t buffer;
        std::ptrdiff_t size;
    };
    inline constexpr Call kCallOg{ 0x11C, 0x131 };
    inline constexpr Call kCallNew{ 0x121, 0x12C };
    inline constexpr std::array<std::uint8_t, 7> kBufferBytes{ 0x4C, 0x8D, 0x8D, 0xC0, 0x14, 0x00, 0x00 };      // lea r9, [rbp+14C0h]
    inline constexpr std::array<std::uint8_t, 8> kSizeBytes{ 0xC7, 0x44, 0x24, 0x20, 0x00, 0x04, 0x00, 0x00 };  // mov dword [rsp+20h], 400h
    inline constexpr std::ptrdiff_t kSizeValue = 4;

    enum class Fit { kGame, kFix, kCut };

    // A text that fills the buffer to its end was cut, one character short of its size for the closing zero.
    constexpr Fit Fits(std::size_t a_length)
    {
        return a_length >= kBufferSize - 1 ? Fit::kCut : a_length >= kGameSize ? Fit::kFix : Fit::kGame;
    }
}
