#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ResourceWakeRules.h"
#include "ScaleformFirstInit.h"
#include "WorldStreaming.h"

#include <REL/Trampoline.h>

namespace fusionfixes::streaming {
namespace {
using TimerFn = std::int64_t (*)(int);
TimerFn stopTimer{};
DWORD* presenting{};
REL::Trampoline trampoline{ "FusionFixes_ResourceWake" };

void WINAPI WaitForPresent(DWORD timeout)
{
    // A frame limiter can leave only a short window between presentations. Keep the original
    // timeout and let the game's loop recheck the flag even on a timeout or spurious wake.
    DWORD busy = 1;
    if (timeout != 1 || (!::WaitOnAddress(presenting, &busy, sizeof(busy), timeout) && ::GetLastError() != ERROR_TIMEOUT))
        ::Sleep(timeout);
}

std::int64_t FinishPresent(int timer)
{
    ::WakeByAddressAll(presenting);
    return stopTimer(timer);
}
}

void InstallResourceWake()
{
    constexpr auto name = "resource worker wake";
    const auto og = VerifiedRuntime(name);
    if (!og) return;
    using namespace fusionframework::ids::WorldStreaming;
    const auto flag = REL::Relocation<std::uintptr_t>{ PresentInProgress }.address();
    const auto sleep = REL::Relocation<std::uintptr_t>{ SleepImport }.address();
    const auto end = REL::Relocation<std::uintptr_t>{ RendererEnd }.address();
    const auto timer = REL::Relocation<std::uintptr_t>{ StopTimer }.address();
    const auto notify = end + 0xA4;
    const auto* clear = reinterpret_cast<const std::uint8_t*>(end + 0x90);
    if (clear[0] != 0xC7 || clear[1] != 0x05 || end + 0x9A + Displacement(clear + 2) != flag ||
        Displacement(clear + 6) != 0 || !scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(notify), notify, timer) ||
        *reinterpret_cast<decltype(&::Sleep)*>(sleep) != &::Sleep) {
        spdlog::warn("{} unchanged: Present completion or Sleep import differs", name);
        return;
    }

    // OG uses separate functions for the resource views that AE inlines in the worker.
    const auto thread = REL::Relocation<std::uintptr_t>{ ResourceThread }.address();
    const auto buffer = REL::Relocation<std::uintptr_t>{ CreateBuffer }.address();
    const std::array sites{
        thread + (*og ? 0x125 : 0x1F5), thread + (*og ? 0xCE8 : 0x29A),
        thread + (*og ? 0xDA7 : 0x315), thread + (*og ? 0xE65 : 0x395),
        thread + (*og ? 0x1D5 : 0x3F5), buffer + 0xD3
    };
    for (const auto site : sites) {
        if (!IsPresentWait(reinterpret_cast<const std::uint8_t*>(site), site, sleep, flag)) {
            spdlog::warn("{} unchanged: unexpected wait loop at {:X}", name, site);
            return;
        }
    }

    presenting = reinterpret_cast<DWORD*>(flag);
    stopTimer = reinterpret_cast<TimerFn>(timer);
    trampoline.create(128);
    trampoline.write_call<5>(notify, &FinishPresent);
    for (const auto site : sites) trampoline.write_call<6>(site, &WaitForPresent);
    spdlog::info("{}: installed on {} graphics waits", name, sites.size());
}
}
