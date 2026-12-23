#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ReferenceProcessingRules.h"
#include "ResourceWakeRules.h"
#include "ScaleformFirstInit.h"
#include "WorldStreaming.h"

#include <REL/Trampoline.h>
#include <atomic>
#include <mutex>

namespace fusionfixes::streaming {
namespace {
using UpdateFn = bool (*)(void*);
using EnqueueFn = void (*)(void*, void*);
using ClockFn = std::int64_t (*)();
using TimerFn = std::int64_t (*)(int);
UpdateFn update{};
EnqueueFn enqueue{};
ClockFn ticks{};
TimerFn startTimer{};
const int* normalMs{};
double ticksPerMs{};
std::size_t modeOffset{};
REL::Trampoline trampoline{ "FusionFixes_ReferenceProcessing" };
thread_local RetryPass* current{};
// The renderer and the game queue can run on different threads.
std::atomic<FrameBudget> latest{};
thread_local std::int64_t presentStart{};

volatile LONG* References(void* task)
{
    return reinterpret_cast<volatile LONG*>(static_cast<std::byte*>(task) + 48);
}

void Retry(void* manager, void* task)
{
    if (!current || !current->Defer(manager, task)) return enqueue(manager, task);
    ::InterlockedIncrement(References(task));
}

bool Process(void* manager)
{
    if (current) return update(manager);
    RetryPass pass{ manager };
    current = &pass;
    const bool result = update(manager);
    current = nullptr;
    // LoadQueuedPriority counts work immediately on return. It may run several passes without another frame.
    for (std::size_t i = 0; i < pass.count; ++i) {
        enqueue(manager, pass.tasks[i]);
        ReleaseTask(pass.tasks[i]);
    }
    if (pass.count) {
        static std::once_flag first;
        std::call_once(first, [&] { spdlog::info("geometry retries: returned {} unfinished tasks after one pass", pass.count); });
    }
    return result;
}

std::int64_t FrameEdge(int timer)
{
    const auto now = ticks();
    if (timer == 2) {
        presentStart = now;
    } else if (timer == 1) {
        auto budget = latest.load(std::memory_order_relaxed);
        budget.Observe((now - budget.start) / ticksPerMs, (presentStart - budget.start) / ticksPerMs);
        budget.start = now;
        latest.store(budget, std::memory_order_relaxed);
    }
    return startTimer(timer);
}

std::int64_t BeginSlice()
{
    const auto now = ticks();
    if (!current || *normalMs != 5 ||
        *reinterpret_cast<const unsigned*>(static_cast<const std::byte*>(current->manager) + modeOffset) != 6) return now;
    const auto budget = latest.load(std::memory_order_relaxed);
    const auto extra = budget.Extra((now - budget.start) / ticksPerMs);
    if (extra != 0) {
        static std::once_flag first;
        std::call_once(first, [&] { spdlog::info("reference budget: adjusted normal slice by {:.2f} ms", extra); });
    }
    // Only this local start sample moves. The loop compares a signed elapsed time against its unmodified budget.
    return now + static_cast<std::int64_t>(extra * ticksPerMs);
}

bool Calls(std::uintptr_t site, std::uintptr_t target)
{
    return scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target);
}

void InstallBudget(bool og, std::uintptr_t queue)
{
    using namespace fusionframework::ids::WorldStreaming;
    const auto timer = REL::Relocation<std::uintptr_t>{ StartTimer }.address();
    const auto clock = REL::Relocation<std::uintptr_t>{ PrecisionTimer }.address();
    const auto end = REL::Relocation<std::uintptr_t>{ RendererEnd }.address();
    const auto setting = REL::Relocation<std::uintptr_t>{ PostProcessMilliseconds }.address();
    const auto* load = reinterpret_cast<const std::uint8_t*>(queue + (og ? 0x6C : 0x62));
    const auto* mode = reinterpret_cast<const std::uint8_t*>(queue + 0x4A);
    const auto compare = queue + (og ? 0x134 : 0x13F);
    modeOffset = og ? 0x1424 : 0x14A4;
    if (!Calls(end + 0x18, timer) || !Calls(end + 0xAE, timer) || !Calls(queue + 0x73, clock) || !Calls(compare, clock) ||
        std::memcmp(mode, "\x41\x83\xBF", 3) || Displacement(mode + 3) != static_cast<int>(modeOffset) || mode[7] != 6 ||
        std::memcmp(load, "\x0F\x44\x3D", 3) || reinterpret_cast<std::uintptr_t>(load + 7) + Displacement(load + 3) != setting ||
        std::memcmp(reinterpret_cast<const void*>(compare + 5), "\x49\x2B\xC5\x48\x3B\x44\x24\x78", 8)) {
        spdlog::warn("reference budget unchanged: frame or queue timer differs");
        return;
    }
    LARGE_INTEGER frequency;
    ::QueryPerformanceFrequency(&frequency);
    ticksPerMs = frequency.QuadPart / 1000.0;
    normalMs = reinterpret_cast<const int*>(setting);
    ticks = reinterpret_cast<ClockFn>(clock);
    startTimer = reinterpret_cast<TimerFn>(timer);
    trampoline.write_call<5>(end + 0x18, &FrameEdge);
    trampoline.write_call<5>(end + 0xAE, &FrameEdge);
    trampoline.write_call<5>(queue + 0x73, &BeginSlice);
    spdlog::info("reference budget: installed for paced 60 FPS gameplay");
}

void InstallRetries(bool og, std::uintptr_t queue)
{
    using namespace fusionframework::ids::WorldStreaming;
    const auto forced = REL::Relocation<std::uintptr_t>{ LoadQueuedPriority }.address() + (og ? 0x207 : 0x20B);
    const auto add = REL::Relocation<std::uintptr_t>{ AddPostProcessTask }.address();
    const auto site = REL::Relocation<std::uintptr_t>{ CombinedPostProcess }.address() + (og ? 0x21 : 0x142);
    const auto* op = reinterpret_cast<const std::uint8_t*>(site);
    if (!Calls(forced, queue) || op[0] != 0xE9 || site + 5 + Displacement(op + 1) != add) {
        spdlog::warn("geometry retries unchanged: queue or retry branch differs");
        return;
    }
    enqueue = reinterpret_cast<EnqueueFn>(add);
    trampoline.write_call<5>(forced, &Process);
    trampoline.write_jmp<5>(site, &Retry);
    spdlog::info("geometry retries: installed for ordinary and forced passes");
}
}

void ReleaseTask(void* task)
{
    if (task && ::InterlockedDecrement(References(task)) == 0) {
        using Destroy = void (*)(void*, unsigned);
        (*reinterpret_cast<Destroy**>(task))[0](task, 1);
    }
}

void InstallReferenceProcessing(bool deferRetries, bool adaptiveBudget)
{
    using namespace fusionframework::ids::WorldStreaming;
    const auto og = VerifiedRuntime("reference processing");
    if (!og) return;
    const auto queue = REL::Relocation<std::uintptr_t>{ UpdateQueue }.address();
    const auto idle = REL::Relocation<std::uintptr_t>{ IdleUpdateIO }.address() + 0x51;
    const auto inlined = *og ? 0 : REL::Relocation<std::uintptr_t>{ OnIdle }.address() + 0x8C5;
    if (!Calls(idle, queue) || (inlined && !Calls(inlined, queue))) {
        spdlog::warn("reference processing unchanged: unexpected idle call");
        return;
    }
    trampoline.create(160);
    update = reinterpret_cast<UpdateFn>(queue);
    if (deferRetries) InstallRetries(*og, queue);
    if (adaptiveBudget) InstallBudget(*og, queue);
    if (!enqueue && !ticks) return;
    trampoline.write_call<5>(idle, &Process);
    if (inlined) trampoline.write_call<5>(inlined, &Process);
}
}
