#include "fusionui/Tasks.h"
#include "core/DeferredTaskQueue.h"
#include "core/GameTasks.h"
#include "game/Tasks.h"

#include <F4SE/F4SE.h>
#include <spdlog/spdlog.h>

#include <utility>
#include <atomic>

namespace fusionui::game {
    namespace {
        std::atomic<const FUSIONUI_HostApi*> taskHost{};
    }

    void SetGameTaskHost(const FUSIONUI_HostApi* host) {
        taskHost.store(host);
    }

    void QueueLocalGameTask(std::function<void()> task) {
        static core::DeferredTaskQueue queue{[](core::DeferredTaskQueue::Task next) {
            if (auto* tasks = F4SE::GetTaskInterface()) tasks->AddTask(std::move(next));
        }};
        // F4SE runs tasks with no catch: an exception from any client's task would end the game.
        queue.Post([task = std::move(task)] {
            try {
                task();
            } catch (const std::exception& error) {
                static std::atomic_flag logged;
                if (!logged.test_and_set()) spdlog::error("FUSIONUI: a game task threw and was skipped: {}", error.what());
            }
        });
    }

    void QueueSave(std::function<void()> save) {
        static core::DeferredTaskQueue queue{[](core::DeferredTaskQueue::Task next) {
            try {
                next();
            } catch (const std::exception& error) {
                spdlog::error("FUSIONUI: a change was not saved: {}", error.what());
            }
        }};
        queue.Post(std::move(save));
    }
}

namespace fusionui {
    void QueueGameTask(std::function<void()> task) {
        if (!core::SubmitHostGameTask(game::taskHost.load(), task)) game::QueueLocalGameTask(std::move(task));
    }
}
