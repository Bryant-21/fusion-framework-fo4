#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace fusionfixes::slots
{
    struct Entry
    {
        Entry* previous;
        Entry* next;
        std::uint64_t page;
        std::uint64_t bytes;
        Entry** slot;
        void* data;
        void* requests;
        std::uint64_t fileVersion;
        Entry* readNext;
        std::uint32_t file;
        std::uint32_t reading;
        std::uint32_t pins;
        std::uint32_t usage;
        std::uint32_t cold;
        std::uint32_t padding;
    };
    static_assert(sizeof(Entry) == 96 && offsetof(Entry, file) == 72);
    inline constexpr std::size_t kSlots = 16384;
    inline constexpr std::size_t kEntries = 8192;

    inline Entry** Find(std::span<Entry*> a_table, Entry* a_tombstone, std::uint32_t a_file, std::uint64_t a_page)
    {
        Entry** firstDeleted = nullptr;
        auto index = a_page & (a_table.size() - 1);
        for (std::size_t remaining = a_table.size(); remaining; --remaining) {
            auto** slot = &a_table[index];
            auto* entry = *slot;
            if (!entry)
                return firstDeleted ? firstDeleted : slot;
            if (entry == a_tombstone) {
                if (!firstDeleted)
                    firstDeleted = slot;
            } else if (entry->file == a_file && entry->page == a_page) {
                return slot;
            }
            index = (5 * index + 1) & (a_table.size() - 1);
        }
        return firstDeleted;
    }

    template <class Publish>
    bool Rebuild(std::span<Entry*> a_table, Entry* a_tombstone, std::span<Entry*> a_scratch, Publish a_publish)
    {
        std::size_t live = 0;
        std::size_t deleted = 0;
        for (auto* entry : a_table) {
            if (entry == a_tombstone)
                ++deleted;
            else if (entry) {
                if (live == a_scratch.size())
                    return false;
                a_scratch[live++] = entry;
            }
        }
        if (deleted <= a_table.size() / 4)
            return false;
        // Entries stay alive and retain their identity; lock-free readers validate any slot they acquired.
        for (auto& slot : a_table)
            a_publish(&slot, nullptr);
        for (std::size_t i = 0; i < live; ++i) {
            auto* entry = a_scratch[i];
            auto** slot = Find(a_table, a_tombstone, entry->file, entry->page);
            entry->slot = slot;
            a_publish(slot, entry);
        }
        return true;
    }

    inline constexpr std::array<std::uint8_t, 20> kFindOg{ 0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x7C,0x24,0x10,0x33,0xC0,0x49,0x8B,0xF8,0x8B,0xDA,0x4C,0x8B,0xD1 };
    inline constexpr std::array<std::uint8_t, 18> kFindAe{ 0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x33,0xC0,0x49,0x8B,0xE8,0x8B,0xF2 };
    inline constexpr std::array<std::uint8_t, 5> kCallOg{ 0xE8,0x33,0xE1,0xFF,0xFF };
    inline constexpr std::array<std::uint8_t, 145> kInlineAe{
        0x83,0xFB,0xFF,0x75,0x0C,0x4D,0x8B,0xBE,0x18,0x02,0,0,0xE9,0x80,0,0,0,
        0x45,0x32,0xD2,0x49,0x8B,0xD4,0x81,0xE2,0xFF,0x3F,0,0,0x41,0xBB,0,0x40,0,0,
        0x0F,0x1F,0x80,0,0,0,0,0x4D,0x8B,0xCF,0x4D,0x8B,0xC7,0x45,0x84,0xD2,0x75,0x59,
        0x49,0x8B,0x86,0xF8,0x01,0,0,0x48,0x8D,0x0C,0xD0,0x48,0x8B,0x04,0xD0,0x48,0x85,0xC0,
        0x75,0x0C,0x4D,0x85,0xC0,0x4C,0x8B,0xF9,0x4D,0x0F,0x45,0xF8,0xEB,0x23,0x49,0x3B,
        0x86,0x10,0x02,0,0,0x75,0x0C,0x4D,0x85,0xFF,0x49,0x0F,0x45,0xCF,0x4C,0x8B,0xF9,0xEB,
        0x11,0x39,0x58,0x48,0x75,0x0C,0x4C,0x39,0x60,0x10,0x75,0x06,0x4C,0x8B,0xF9,0x41,
        0xB2,0x01,0x48,0x8D,0x14,0x92,0x48,0xFF,0xC2,0x81,0xE2,0xFF,0x3F,0,0,0x49,0x83,
        0xEB,0x01,0x75,0x9C,0x45,0x33,0xC9 };

    inline std::array<std::uint8_t, 48> LookupStub(std::uintptr_t a_hook, std::uintptr_t a_resume)
    {
        std::array<std::uint8_t, 48> code{
            0x48,0x83,0xEC,0x20,0x4C,0x89,0xF1,0x89,0xDA,0x4D,0x89,0xE0,0x48,0xB8,
            0,0,0,0,0,0,0,0,0xFF,0xD0,0x49,0x89,0xC7,0x45,0x33,0xC9,0x48,0x83,0xC4,0x20,
            0xFF,0x25,0,0,0,0 };
        std::memcpy(code.data() + 14, &a_hook, 8);
        std::memcpy(code.data() + 40, &a_resume, 8);
        return code;
    }
    void Install(bool a_enabled);
}
