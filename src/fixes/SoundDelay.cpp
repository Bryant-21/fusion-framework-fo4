#include "fusionframework/Game.h"
#include "SoundDelay.h"

#include "../GameIDs.h"

#include <algorithm>
#include <atomic>

namespace fusionfixes::sounddelay {
    namespace {
        // A new sound waits for the rest of one sleep of the sound thread and one whole sleep: 33 to 66 ms with the game's 33.
        constexpr std::uint32_t kSleepMs = 5;
    }

    void Apply(bool a_on)
    {
        static auto* const setting = RE::GetINISetting("uAudioThreadSleepTimeGameMode:Audio");
        if (!setting) {
            if (a_on)
                spdlog::error("sound delay unchanged: the game has no uAudioThreadSleepTimeGameMode");
            return;
        }
        static const auto stock = setting->GetUInt();
        const auto wanted = a_on ? std::min(stock, kSleepMs) : stock;
        auto previous = setting->GetUInt();
        if (previous == wanted)
            return;
        setting->SetUInt(wanted);
        spdlog::info("sound delay: the sound thread sleeps {} ms in play, {} before", wanted, previous);

        // The game copies the setting to its thread when a menu closes. In a menu the thread has the menus' own value.
        const auto* manager = RE::BSAudioManager::GetSingleton();
        if (!manager || !manager->updateThread)
            return;
        spdlog::info("sound delay: the sound thread's id is {}", manager->audioThreadID);
        auto& sleep = *reinterpret_cast<std::uint32_t*>(reinterpret_cast<std::byte*>(manager->updateThread) + fusionframework::ids::Sound::kThreadSleepMs);
        std::atomic_ref{ sleep }.compare_exchange_strong(previous, wanted);
    }
}
