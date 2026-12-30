#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <span>
#include <vector>

namespace fusionfixes::loadcleanup {
    // Records made in play have ids from here on.
    inline constexpr std::uint32_t kFirstCreated = 0xFF000000;

    // mov rcx, [entry+8] (the record), then its store on the stack.
    inline constexpr std::array<std::uint8_t, 9> kReadOg{ 0x48, 0x8B, 0x4B, 0x08, 0x48, 0x89, 0x4C, 0x24, 0x40 };
    inline constexpr std::array<std::uint8_t, 8> kReadAe{ 0x49, 0x8B, 0x4F, 0x08, 0x48, 0x89, 0x4D, 0x87 };
    inline constexpr std::size_t kLoadSize = 4;

    // Takes the place of that read: an entry whose id is below the limit gives no record, which the loop skips. The limit is
    // the last four bytes of the stub; 0 keeps every record, as the game does.
    inline std::vector<std::uint8_t> Stub(bool a_og, std::uintptr_t a_back)
    {
        std::vector<std::uint8_t> code{ 0x8B, 0x0D, 0x00, 0x00, 0x00, 0x00 };  // mov ecx, [rip+limit]
        const auto append = [&](std::span<const std::uint8_t> a_bytes) { code.insert(code.end(), a_bytes.begin(), a_bytes.end()); };
        if (a_og)
            append(std::array<std::uint8_t, 2>{ 0x39, 0x0B });  // cmp [rbx], ecx
        else
            append(std::array<std::uint8_t, 3>{ 0x41, 0x39, 0x0F });  // cmp [r15], ecx
        append(std::array<std::uint8_t, 7>{ 0xB9, 0x00, 0x00, 0x00, 0x00, 0x72, kLoadSize });  // mov ecx, 0; jb over the load
        append(a_og ? std::span<const std::uint8_t>{ kReadOg } : kReadAe);
        append(std::array<std::uint8_t, 6>{ 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });  // jmp a_back
        const auto back = code.size();
        code.resize(back + sizeof(a_back) + sizeof(std::uint32_t));
        std::memcpy(code.data() + back, &a_back, sizeof(a_back));
        const auto limit = static_cast<std::int32_t>(code.size() - sizeof(std::uint32_t) - 6);
        std::memcpy(code.data() + 2, &limit, sizeof(limit));
        return code;
    }
}
