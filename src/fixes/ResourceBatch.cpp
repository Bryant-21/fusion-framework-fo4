#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ResourceBatchRules.h"
#include "ResourceWakeRules.h"
#include "WorldStreaming.h"

#include <REL/Trampoline.h>
#include <atomic>
#include <mutex>

namespace fusionfixes::streaming {
namespace {
std::atomic<std::uint64_t> generation{};
REL::Trampoline trampoline{ "FusionFixes_ResourceBatch" };

HANDLE WINAPI NewWorkerEvent(LPSECURITY_ATTRIBUTES attributes, BOOL manual, BOOL initial, LPCSTR name)
{
    // Windows can recycle the old worker's handle.
    generation.fetch_add(1, std::memory_order_acq_rel);
    return ::CreateEventA(attributes, manual, initial, name);
}

DWORD WINAPI WaitForRequests(HANDLE event, DWORD timeout, BOOL alertable)
{
    const auto result = ::WaitForSingleObjectEx(event, timeout, alertable);
    generation.fetch_add(1, std::memory_order_acq_rel);
    return result;
}

BOOL WINAPI SignalBuffers(HANDLE event)
{
    thread_local BufferWake last;
    // Publish the queued request before testing whether the worker has already woken.
    // A concurrent wait either sees this request before draining or starts a new generation.
    const auto before = generation.fetch_add(0, std::memory_order_acq_rel);
    if (last.Covers(event, before)) {
        static std::once_flag first;
        std::call_once(first, [] { spdlog::info("resource batching: coalesced a graphics worker wake"); });
        return TRUE;
    }
    const auto result = ::SetEvent(event);
    last.Record(event, before, result != FALSE);
    return result;
}

template <class Fn>
bool IsImport(std::uintptr_t site, const REL::VariantID& id, Fn expected, std::uint8_t branch = 0x15)
{
    const auto* op = reinterpret_cast<const std::uint8_t*>(site);
    const auto slot = REL::Relocation<std::uintptr_t>{ id }.address();
    return op[0] == 0xFF && op[1] == branch && site + 6 + Displacement(op + 2) == slot &&
           *reinterpret_cast<Fn*>(slot) == expected;
}
}

void InstallResourceBatch()
{
    constexpr auto name = "resource batching";
    const auto og = VerifiedRuntime(name);
    if (!og) return;
    using namespace fusionframework::ids::WorldStreaming;
    const auto create = REL::Relocation<std::uintptr_t>{ ResourceCreatorCtor }.address() + (*og ? 0x1C0 : 0x4A0);
    const auto wait = REL::Relocation<std::uintptr_t>{ ResourceThread }.address() + (*og ? 0x4D : 0x5F);
    const auto buffer = REL::Relocation<std::uintptr_t>{ AddBufferToCreate }.address() + (*og ? 0x160 : 0x1D0);
    const auto view = REL::Relocation<std::uintptr_t>{ AddBufferSRV }.address() + (*og ? 0xA7 : 0xA9);
    if (!IsImport(create, CreateEventImport, &::CreateEventA) ||
        !IsImport(wait, WaitForSingleObjectExImport, &::WaitForSingleObjectEx) ||
        !IsImport(buffer, SetEventImport, &::SetEvent) ||
        *reinterpret_cast<const std::uint8_t*>(view) != 0x48 || !IsImport(view + 1, SetEventImport, &::SetEvent, 0x25)) {
        spdlog::warn("{} unchanged: unexpected worker event or buffer queue site", name);
        return;
    }
    trampoline.create(64);
    trampoline.write_call<6>(create, &NewWorkerEvent);
    trampoline.write_call<6>(wait, &WaitForRequests);
    trampoline.write_call<6>(buffer, &SignalBuffers);
    trampoline.write_jmp<6>(view + 1, &SignalBuffers);
    spdlog::info("{}: installed on buffer and shader view submissions", name);
}
}
