#pragma once
// The left attack detour's code (no engine includes), doctested in tests/services_tests.cpp.
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace fusionframework::lefthand {
// Where MinHook writes the original's address (the detour's `original`).
inline constexpr std::size_t kOriginalSlot = 40;

// The detour of AttackBlockHandler::HandleLeftAttackEvent. It asks `consumed(handler, event)` and returns if the answer
// is true. Otherwise it jumps to the original with rax, rcx, rdx and the stack as the caller left them. Patches at the
// function's entry by other plugins can read the caller's registers and return address there (Toggle Aim reads
// HandleEvent's al, rdi and return address), and a C++ detour that called the original would change all three.
// shortcut: no unwind info, so a crash log's stack walk from inside a handler stops here; register it with
// RtlAddFunctionTable if those stacks are ever needed past the handler.
inline std::array<std::uint8_t, kOriginalSlot + 8> PassThroughStub(std::uintptr_t consumed)
{
    std::array<std::uint8_t, kOriginalSlot + 8> code{
        0x51,                                // push rcx
        0x52,                                // push rdx
        0x50,                                // push rax
        0x48, 0x83, 0xEC, 0x20,              // sub rsp, 0x20: with the three pushes the call is 16-byte aligned
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rax, consumed
        0xFF, 0xD0,                          // call rax
        0x48, 0x83, 0xC4, 0x20,              // add rsp, 0x20
        0x84, 0xC0,                          // test al, al
        0x58,                                // pop rax
        0x5A,                                // pop rdx
        0x59,                                // pop rcx
        0x75, 0x06,                          // jnz ret
        0xFF, 0x25, 0x04, 0x00, 0x00, 0x00,  // jmp [original]
        0xC3,                                // ret
        0xCC, 0xCC, 0xCC,
    };
    std::memcpy(code.data() + 9, &consumed, sizeof(consumed));
    return code;
}
}  // namespace fusionframework::lefthand
