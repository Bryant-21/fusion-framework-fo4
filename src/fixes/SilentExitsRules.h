#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string_view>

namespace fusionfixes::silentexits {
    // Text in a buffer on the stack, cut at its end: a broken process may not be able to allocate.
    template <std::size_t N>
    class Line {
    public:
        Line& operator<<(std::string_view a_text)
        {
            const auto length = a_text.size() < N - size_ ? a_text.size() : N - size_;
            std::memcpy(text_ + size_, a_text.data(), length);
            size_ += length;
            return *this;
        }

        Line& Hex(std::uint64_t a_value)
        {
            char digits[16];
            const auto end = std::to_chars(digits, digits + sizeof(digits), a_value, 16).ptr;
            return *this << std::string_view{ digits, end };
        }

        std::string_view View() const { return { text_, size_ }; }

    private:
        char text_[N];
        std::size_t size_ = 0;
    };

    // The name a DLL gives itself in its export table; empty without one. Reads the mapped image only: asking Windows takes
    // the loader's lock, which another thread may hold for good.
    inline std::string_view ImageName(std::span<const std::uint8_t> a_image)
    {
        const auto read = [&](std::size_t a_offset) {
            std::uint32_t value = 0;
            if (a_offset + sizeof(value) <= a_image.size())
                std::memcpy(&value, a_image.data() + a_offset, sizeof(value));
            return value;
        };
        constexpr std::size_t kHeaderOffset = 0x3C, kExports = 0x88, kExportName = 0xC;
        const auto exports = read(std::size_t{ read(kHeaderOffset) } + kExports);
        const auto name = exports ? read(std::size_t{ exports } + kExportName) : 0;
        if (!name || name >= a_image.size())
            return {};
        const auto* text = reinterpret_cast<const char*>(a_image.data() + name);
        return { text, strnlen(text, a_image.size() - name < 64 ? a_image.size() - name : 64) };
    }
}
