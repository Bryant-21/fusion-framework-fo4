#pragma once
// Pure logic: no RE:: types, so the host tests can include it.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <optional>
#include <string>
#include <string_view>

namespace fusionfixes::englishtext
{
    // Nullopt when `text` is already UTF-8. Windows gives the five bytes Windows-1252 leaves undefined (81 8D 8F 90 9D) the
    // control character of the same number.
    inline std::optional<std::string> Windows1252ToUtf8(std::string_view text)
    {
        constexpr UINT kWindows1252 = 1252;
        const auto size = static_cast<int>(text.size());
        if (size == 0 || ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0) > 0) return std::nullopt;
        std::wstring wide(text.size(), L'\0');
        const auto wideSize = ::MultiByteToWideChar(kWindows1252, 0, text.data(), size, wide.data(), size);
        std::string utf8(static_cast<std::size_t>(::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, nullptr, 0, nullptr, nullptr)), '\0');
        ::WideCharToMultiByte(CP_UTF8, 0, wide.data(), wideSize, utf8.data(), static_cast<int>(utf8.size()), nullptr, nullptr);
        return utf8;
    }
}
