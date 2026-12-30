#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

namespace fusionfixes::recordparts {
    // The game's list of a record's parts: the record, then a pointer for each part or null. No version fills 23.
    constexpr std::size_t kParts = 46;
    using Parts = std::array<const std::byte*, kParts>;
    constexpr std::size_t kPropertySheet = 40;

    // The parts the game asks the record for; two records of one class may answer differently.
    constexpr bool AskedEachTime(std::size_t a_part)
    {
        switch (a_part) {
        case 5:
        case 35:
        case 36:
        case 37:
        case 38:
        case 40:
        case 41:
        case 42:
        case 43:
        case 44:
        case 45:
            return true;
        default:
            return false;
        }
    }

    // Where a class keeps its parts, counted from the start of the record.
    struct Class {
        struct Part {
            std::uint32_t part;
            std::int32_t distance;
        };
        std::uintptr_t id = 0;  // its table of virtual functions
        std::vector<Part> parts;
        std::optional<std::int32_t> propertySheet;

        void Place(const std::byte* a_record, Parts& a_out) const
        {
            a_out.fill(nullptr);
            a_out[0] = a_record;
            for (const auto& part : parts)
                a_out[part.part] = a_record + part.distance;
        }

        const std::byte* PropertySheet(const std::byte* a_record) const { return propertySheet ? a_record + *propertySheet : nullptr; }
    };

    // `a_parts` is the game's own answer for `a_record`, `a_sheet` its class's property sheet, which that answer can hide.
    inline std::unique_ptr<Class> Learn(std::uintptr_t a_id, const std::byte* a_record, const Parts& a_parts, const std::byte* a_sheet)
    {
        auto learned = std::make_unique<Class>();
        learned->id = a_id;
        for (std::uint32_t i = 1; i < kParts; ++i)
            if (a_parts[i] && !AskedEachTime(i))
                learned->parts.push_back({ i, static_cast<std::int32_t>(a_parts[i] - a_record) });
        if (a_sheet)
            learned->propertySheet = static_cast<std::int32_t>(a_sheet - a_record);
        return learned;
    }

    // Many threads read while one adds; an entry never changes and never goes away.
    template <std::size_t Slots = 2048>
    class Classes {
    public:
        const Class* Find(std::uintptr_t a_id) const
        {
            for (std::size_t i = 0; i < Slots; ++i) {
                const auto* entry = _slots[(Start(a_id) + i) % Slots].load(std::memory_order_acquire);
                if (!entry || entry->id == a_id)
                    return entry;
            }
            return nullptr;
        }

        // False when another thread was first or half the slots are taken.
        bool Add(std::unique_ptr<Class> a_class)
        {
            const std::scoped_lock lock{ _adding };
            if (Find(a_class->id) || _count >= Slots / 2)
                return false;
            auto slot = Start(a_class->id);
            while (_slots[slot].load(std::memory_order_relaxed))
                slot = (slot + 1) % Slots;
            _slots[slot].store(a_class.release(), std::memory_order_release);
            ++_count;
            return true;
        }

        std::size_t Size() const { return _count; }

    private:
        static std::size_t Start(std::uintptr_t a_id) { return static_cast<std::size_t>((a_id >> 3) * 0x9E3779B97F4A7C15 >> 32) % Slots; }

        std::array<std::atomic<const Class*>, Slots> _slots{};
        std::atomic_size_t _count{ 0 };
        std::mutex _adding;
    };
}
