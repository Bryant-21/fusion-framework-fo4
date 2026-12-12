#include "core/MenuSound.h"

#include <atomic>

namespace fusionui::core::menusound {
    namespace {
        std::atomic<Player> player{nullptr};
    }

    void SetPlayer(Player p) { player.store(p); }

    void Play(const char* editorId) {
        if (const auto p = player.load()) p(editorId);
    }
}
