#pragma once
#include <cstdint>
#include <mutex>

namespace fusionui::core {
    // The UI host is dormant until a client registers: a framework-only install pays for no hooks or D3D.
    // Each call returns the start stages to run now, each at most once: those reached while a client exists.
    class StartGate {
    public:
        enum Stage : std::uint32_t { kPostLoad = 1u << 0, kGameDataReady = 1u << 1 };

        std::uint32_t Reach(Stage stage) {
            std::scoped_lock guard(mutex_);
            reached_ |= stage;
            return DueLocked();
        }
        std::uint32_t Want() {
            std::scoped_lock guard(mutex_);
            wanted_ = true;
            return DueLocked();
        }

    private:
        std::uint32_t DueLocked() {
            if (!wanted_) return 0;
            const auto due = reached_ & ~done_;
            done_ |= due;
            return due;
        }

        std::mutex mutex_;
        std::uint32_t reached_{};
        std::uint32_t done_{};
        bool wanted_{};
    };
}
