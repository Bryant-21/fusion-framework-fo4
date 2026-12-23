#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "ShapeBatchRules.h"
#include "WorldStreaming.h"

#include <REL/Trampoline.h>
#include <atomic>

namespace fusionfixes::streaming {
namespace {
using Buffer = RE::BSGraphics::Buffer;
static_assert(offsetof(Buffer, pendingRequests) == 0x44);
using TraverseFn = unsigned (*)(void*, void**);
using ProcessFn = void (*)(void*, void*);
using WaitFn = void (*)(Buffer*, bool);
TraverseFn traverse{};
ProcessFn processShape{};
WaitFn waitBuffer{};
REL::Trampoline trampoline{ "FusionFixes_ShapeBatch" };
thread_local ShapeBatch* current{};
std::atomic<std::uint64_t> pairs{};

unsigned Unpack(void* root, void** capture)
{
    // ThreadProc keeps the source tree alive until this call returns and only then signals completion.
    ShapeBatch batch{ *capture };
    struct Restore {
        ShapeBatch* previous;
        ~Restore() { current = previous; }
    } restore{ current };
    current = restore.previous ? nullptr : &batch;
    const auto result = traverse(root, capture);
    current = nullptr;
    batch.Finish(processShape);
    return result;
}

void VisitShape(void* task, void* shape)
{
    if (!current) return processShape(task, shape);
    current->Visit(task, shape, processShape);
}

void WaitShape(Buffer* buffer, bool escalate)
{
    if (current && buffer && !escalate) {
        if (current->nested) {
            current->submitted = true;
        } else if (current->partner &&
                   std::atomic_ref{ buffer->pendingRequests.load_unchecked() }.load(std::memory_order_relaxed) &&
                   current->WhilePending(processShape)) {
            const auto count = pairs.fetch_add(1, std::memory_order_relaxed) + 1;
            if (count == 1 || count % 4096 == 0)
                spdlog::info("shape batching: {} pairs reached buffer waits", count);
        }
    }
    waitBuffer(buffer, escalate);
}

bool Calls(std::uintptr_t site, std::uintptr_t target)
{
    return scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target);
}
}

void InstallShapeBatch()
{
    constexpr auto name = "shape batching";
    const auto og = VerifiedRuntime(name);
    if (!og) return;
    using namespace fusionframework::ids::WorldStreaming;
    const auto worker = REL::Relocation<std::uintptr_t>{ UnpackerThread }.address() + (*og ? 0x16B : 0xCE);
    const auto visit = REL::Relocation<std::uintptr_t>{ TraverseGeometry }.address();
    const auto leaf = visit + (*og ? 0x41 : 0x3E);
    const auto process = REL::Relocation<std::uintptr_t>{ ProcessTriShape }.address();
    const auto plain = REL::Relocation<std::uintptr_t>{ BuildTriShapeData }.address() + (*og ? 0xFD2 : 0xF0D);
    const auto merged = REL::Relocation<std::uintptr_t>{ BuildMergeInstancedTriShapeData }.address() + (*og ? 0x9A2 : 0xA9F);
    const auto wait = REL::Relocation<std::uintptr_t>{ WaitBufferUntilReady }.address();
    if (!Calls(worker, visit) || !Calls(leaf, process) ||
        !Calls(plain, wait) || !Calls(plain + 11, wait) || !Calls(merged, wait) || !Calls(merged + 11, wait)) {
        spdlog::warn("{} unchanged: unexpected unpacker or buffer wait site", name);
        return;
    }
    traverse = reinterpret_cast<TraverseFn>(visit);
    processShape = reinterpret_cast<ProcessFn>(process);
    waitBuffer = reinterpret_cast<WaitFn>(wait);
    trampoline.create(128);
    for (const auto site : { plain, plain + 11, merged, merged + 11 })
        trampoline.write_call<5>(site, &WaitShape);
    trampoline.write_call<5>(leaf, &VisitShape);
    trampoline.write_call<5>(worker, &Unpack);
    spdlog::info("{}: installed for combined scenery workers", name);
}
}
