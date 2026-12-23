#pragma once

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace fusionfixes::stucklod {
    // IncQueuedDistantRefCount writes 0xFFFFFFFF and AttachToWorld writes all ones while refs are queued;
    // a real fade-in time is appTimer milliseconds.
    inline constexpr std::uint64_t kWaitingFadeInTime = 0xFFFFFFFFull;
    // A distant ref that is still really loading after this long is rarer than a leaked count.
    inline constexpr std::uint64_t kStuckAfterMs = 10000;
    inline constexpr std::uint64_t kScanIntervalMs = 250;

    constexpr bool IsWaiting(std::uint64_t a_fadeInTime) { return a_fadeInTime >= kWaitingFadeInTime; }

    // Tracks, per loaded cell, since when it has been waiting for its queued distant refs.
    class WaitTracker {
    public:
        // One scan: Observe every attached cell, then EndScan. a_data identifies the cell's LOADED_CELL_DATA,
        // a_cell the cell, so a reused allocation starts over. True once the cell has waited kStuckAfterMs.
        bool Observe(std::uintptr_t a_data, std::uintptr_t a_cell, bool a_waiting, std::uint64_t a_nowMs)
        {
            if (!a_waiting) {
                _cells.erase(a_data);
                return false;
            }
            auto [it, added] = _cells.try_emplace(a_data, Entry{ a_cell, a_nowMs, true });
            auto& entry = it->second;
            if (!added && entry.cell != a_cell)
                entry = Entry{ a_cell, a_nowMs, true };
            entry.seen = true;
            if (a_nowMs - entry.since < kStuckAfterMs)
                return false;
            _cells.erase(it);
            return true;
        }
        // Forgets cells this scan did not see (detached or unloaded).
        void EndScan()
        {
            for (auto it = _cells.begin(); it != _cells.end();) {
                if (!it->second.seen) {
                    it = _cells.erase(it);
                } else {
                    it->second.seen = false;
                    ++it;
                }
            }
        }
        void Clear() { _cells.clear(); }
        [[nodiscard]] std::size_t Tracked() const { return _cells.size(); }

    private:
        struct Entry {
            std::uintptr_t cell{};
            std::uint64_t since{};
            bool seen{};
        };
        std::unordered_map<std::uintptr_t, Entry> _cells;
    };
}
