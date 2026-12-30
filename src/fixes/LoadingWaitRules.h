#pragma once

#include <Windows.h>

#include <chrono>

namespace fusionfixes::loadingwait {
    // The player's job runs every frame and is nearly always over at once: a sleep there would make each frame longer.
    inline constexpr std::chrono::microseconds kSpinFirst{ 250 };
    inline constexpr std::chrono::milliseconds kWorthALine{ 20 };
    // Only a safety net: the job and every message end the sleep at once.
    inline constexpr DWORD kLongestSleepMs = 10;

    constexpr bool SleepDue(bool a_on, std::chrono::nanoseconds a_waited)
    {
        return a_on && a_waited >= kSpinFirst;
    }

    constexpr bool WorthALine(std::chrono::nanoseconds a_waited)
    {
        return a_waited >= kWorthALine;
    }

    // MWMO_INPUTAVAILABLE: a message that was looked at but not taken must not be slept over.
    inline void SleepUntilDoneOrMessage(HANDLE a_done)
    {
        ::MsgWaitForMultipleObjectsEx(1, &a_done, kLongestSleepMs, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
}
