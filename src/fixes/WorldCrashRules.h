#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <span>
#include <vector>

namespace fusionfixes::worldcrashes {
    // The game keeps the grid coordinates of a cell in 16 bits, so past this no cell can answer to a position.
    inline constexpr float kGridEdge = 32767.0F * 4096.0F;

    inline bool OnGrid(float a_x, float a_y, float a_z)
    {
        return std::isfinite(a_z) && std::abs(a_x) < kGridEdge && std::abs(a_y) < kGridEdge;
    }

    namespace detail {
        inline void Append(std::vector<std::uint8_t>& a_code, std::initializer_list<std::uint8_t> a_bytes)
        {
            a_code.insert(a_code.end(), a_bytes);
        }

        inline void AppendAddress(std::vector<std::uint8_t>& a_code, std::uintptr_t a_address)
        {
            const auto at = a_code.size();
            a_code.resize(at + sizeof(a_address));
            std::memcpy(a_code.data() + at, &a_address, sizeof(a_address));
        }

        // Every patched site is in a function body, where rsp is 16-byte aligned.
        inline void AppendCall(std::vector<std::uint8_t>& a_code, std::uint8_t a_stack, std::uintptr_t a_target)
        {
            Append(a_code, { 0x48, 0x83, 0xEC, a_stack, 0x48, 0xB8 });  // sub rsp, a_stack; mov rax, a_target
            AppendAddress(a_code, a_target);
            Append(a_code, { 0xFF, 0xD0, 0x48, 0x83, 0xC4, a_stack });  // call rax; add rsp, a_stack
        }

        inline void AppendJump(std::vector<std::uint8_t>& a_code, std::uintptr_t a_target)
        {
            Append(a_code, { 0xFF, 0x25, 0x00, 0x00, 0x00, 0x00 });
            AppendAddress(a_code, a_target);
        }
    }

    // mov [r15+0xE0], rbx: TESObjectREFR::Load stores the base object it looked up, also when there is none.
    inline constexpr std::array<std::uint8_t, 7> kStoreBase{ 0x49, 0x89, 0x9F, 0xE0, 0x00, 0x00, 0x00 };

    // Called in the store's place. a_missing(reference, plugin, form id) picks the base when the lookup gave none; the
    // form id is at [rbp+a_formID]. The base has to be settled here: Load skips the position of an object without one.
    inline std::vector<std::uint8_t> StoreBaseStub(std::uint8_t a_formID, std::uintptr_t a_missing)
    {
        std::vector<std::uint8_t> code{
            0x48, 0x85, 0xDB,  // test rbx, rbx
            0x75, 0x00,        // jne store
            0x49, 0x8B, 0xCF,  // mov rcx, r15
            0x49, 0x8B, 0xD5,  // mov rdx, r13
            0x44, 0x8B, 0x45, a_formID  // mov r8d, [rbp+a_formID]
        };
        detail::AppendCall(code, 0x28, a_missing);
        detail::Append(code, { 0x48, 0x8B, 0xD8 });  // mov rbx, rax
        code[4] = static_cast<std::uint8_t>(code.size() - 5);
        code.insert(code.end(), kStoreBase.begin(), kStoreBase.end());
        code.push_back(0xC3);
        return code;
    }

    // mov <base>, [<reference>+0xE0], both in the first eight registers.
    using LoadBase = std::array<std::uint8_t, 7>;

    // Jumped to in the load's place: goes on at a_resume, or without a base tells a_missing(reference) and leaves for a_skip
    // with rax 0.
    inline std::vector<std::uint8_t> LoadBaseStub(const LoadBase& a_load, std::uintptr_t a_missing, std::uintptr_t a_resume, std::uintptr_t a_skip)
    {
        const std::uint8_t base = a_load[2] >> 3 & 7;
        const std::uint8_t reference = a_load[2] & 7;
        std::vector<std::uint8_t> code{ a_load.begin(), a_load.end() };
        detail::Append(code, { 0x48, 0x85, static_cast<std::uint8_t>(0xC0 | base << 3 | base), 0x74, 14 });  // test base, base; je missing
        detail::AppendJump(code, a_resume);
        detail::Append(code, { 0x48, 0x8B, static_cast<std::uint8_t>(0xC8 | reference) });  // missing: mov rcx, reference
        detail::AppendCall(code, 0x20, a_missing);
        detail::Append(code, { 0x33, 0xC0 });  // xor eax, eax
        detail::AppendJump(code, a_skip);
        return code;
    }

    // and dword [rax+8], 0x3FF; mov rcx, [<entry>+8]: clears the handle bits next to the reference count, which other
    // threads change at the same time with locked instructions. rax already holds what the second one loads.
    inline constexpr std::array<std::uint8_t, 7> kClearHandle{ 0x81, 0x60, 0x08, 0xFF, 0x03, 0x00, 0x00 };
    inline constexpr std::array<std::uint8_t, 11> kClearHandleLocked{
        0xF0, 0x81, 0x60, 0x08, 0xFF, 0x03, 0x00, 0x00,  // lock and dword [rax+8], 0x3FF
        0x48, 0x8B, 0xC8                                 // mov rcx, rax
    };

    inline bool ClearsHandle(std::span<const std::uint8_t, 11> a_code)
    {
        const bool rcxFromEntry = (a_code[7] == 0x48 && (a_code[9] == 0x4B || a_code[9] == 0x4E || a_code[9] == 0x4F)) ||
                                  (a_code[7] == 0x49 && a_code[9] == 0x4E);
        return std::memcmp(a_code.data(), kClearHandle.data(), kClearHandle.size()) == 0 && rcxFromEntry && a_code[8] == 0x8B && a_code[10] == 0x08;
    }
}
