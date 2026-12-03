#pragma once

#include <algorithm>
#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace fusionui::core {
    // MenuControls walks its handler array holding a pointer into it, so a change that reallocates the array under
    // that walk makes the game read a freed block (crash 2026-12-02). Changes wait here until the walk is about to start.
    template <class User>
    class HandlerQueue {
    public:
        enum class Op { kAppend, kFront, kRemove };

        // kAppend adds the user once at the end; kFront moves it to (or inserts it at) the front; kRemove takes it out.
        void Post(User user, Op op) {
            std::scoped_lock guard(lock_);
            pending_.emplace_back(user, op);
            any_.store(true, std::memory_order_release);
        }

        template <class Array>
        void Apply(Array& handlers) {
            if (!any_.load(std::memory_order_acquire)) return;
            std::scoped_lock guard(lock_);
            for (const auto& [user, op] : pending_) {
                const auto it = std::find(handlers.begin(), handlers.end(), user);
                if (op == Op::kRemove) {
                    if (it != handlers.end()) handlers.erase(it);
                } else if (it == handlers.end()) {
                    if (op == Op::kFront) handlers.insert(handlers.begin(), user);
                    else handlers.push_back(user);
                } else if (op == Op::kFront && it != handlers.begin()) {
                    handlers.erase(it);
                    handlers.insert(handlers.begin(), user);
                }
            }
            pending_.clear();
            any_.store(false, std::memory_order_relaxed);
        }

    private:
        std::mutex lock_;
        std::vector<std::pair<User, Op>> pending_;
        std::atomic<bool> any_{};
    };
}
