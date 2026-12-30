#pragma once
#include <Windows.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <mutex>

namespace fusionframework::hooks {
// A plugin that hooks a function after us can follow MinHook's jumps to our detour and patch its first instructions. If it
// moves them without correcting addresses relative to the instruction, a detour that starts with one reads garbage. So a
// hook jumps here first: 16 one-byte NOPs, which can be copied, cut or skipped at any length, then a jump to the detour.
// Fusion Shaders reads these bytes to tell our hooks from a stranger's (RelayTarget): change both together.
inline void* MakeEntry(void* a_detour)
{
    constexpr std::size_t kNops = 16, kEntrySize = 32, kPageSize = 4096;
    static std::mutex lock;
    static std::byte* page = nullptr;
    static std::size_t used = 0;
    const std::scoped_lock guard(lock);
    if (!page || used == kPageSize) {
        page = static_cast<std::byte*>(::VirtualAlloc(nullptr, kPageSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
        used = 0;
        if (!page) return a_detour;
    }
    auto* entry = page + used;
    used += kEntrySize;
    std::fill_n(entry, kNops, std::byte{ 0x90 });
    constexpr std::uint8_t kJumpToNextQword[]{ 0xFF, 0x25, 0, 0, 0, 0 };
    std::memcpy(entry + kNops, kJumpToNextQword, sizeof(kJumpToNextQword));
    std::memcpy(entry + kNops + sizeof(kJumpToNextQword), &a_detour, sizeof(a_detour));
    return entry;
}
}
