#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <thread>

namespace fusionfixes::materialrelease {
// The head of BSShaderMaterial.
struct Material
{
    void* vtable;
    std::int32_t uses;
    std::byte unk0C[0x20];
    std::uint32_t key;
};
static_assert(offsetof(Material, uses) == 0x08);
static_assert(offsetof(Material, key) == 0x2C);

// BSMaterialManager, the same on OG, NG and AE.
struct Table
{
    void* unk00;
    const void** slots;
    std::uint32_t size;
    std::uint32_t used;
    std::uint32_t growsAt;
    std::uint32_t unique;
    // The number of readers, or the top bit for the one writer.
    std::uint32_t lock;
};
static_assert(offsetof(Table, lock) == 0x20);

class Exclusive
{
public:
    explicit Exclusive(Table& a_table) : lock(a_table.lock)
    {
        for (int tries = 0;; ++tries) {
            std::uint32_t free = 0;
            if (lock.compare_exchange_strong(free, 0x80000000)) return;
            if (tries < 10000) std::this_thread::yield();
            else std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
    }
    ~Exclusive() { lock = 0; }
    Exclusive(const Exclusive&) = delete;
    Exclusive& operator=(const Exclusive&) = delete;

private:
    std::atomic_ref<std::uint32_t> lock;
};

// The caller holds the lock. `gone` marks a slot that a search goes past.
inline void Remove(Table& table, const Material& material, const void* gone)
{
    auto slot = material.key & (table.size - 1);
    for (std::uint32_t tries = 0; tries < table.size; ++tries, slot = (5 * slot + 1) & (table.size - 1)) {
        if (table.slots[slot] != &material) continue;
        table.slots[slot] = gone;
        --table.used;
        return;
    }
}

// Gives up one use. True: it was the last one, nobody can find the material any more, and the caller deletes it. The
// last use ends under the lock, because until then another thread can find the material in the table and use it.
template <class Lock = Exclusive>
bool Release(Table& table, Material& material, const void* gone)
{
    const std::atomic_ref uses{ material.uses };
    for (auto count = uses.load(); count != 1;)
        if (uses.compare_exchange_weak(count, count - 1)) return false;
    const Lock guard{ table };
    if (--uses != 0) return false;
    Remove(table, material, gone);
    return true;
}
}
