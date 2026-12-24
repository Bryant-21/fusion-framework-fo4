#pragma once

#include "fusionui/Abi.h"

#include <functional>

namespace fusionui::game {
    void SetGameTaskHost(const FUSIONUI_HostApi* host);
    void QueueLocalGameTask(std::function<void()> task);
    // Writes a file on a thread of its own, one after another: a busy disk can hold a write for half a minute, and the game
    // would stand still for as long.
    void QueueSave(std::function<void()> save);
}
