#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "ShapeBatchRules.h"
#include "WorldStreaming.h"

#include <REL/Trampoline.h>
#include <atomic>
#include <chrono>
#include <vector>

namespace fusionfixes::streaming {
namespace {
using Buffer = RE::BSGraphics::Buffer;
using TraverseFn = unsigned (*)(RE::NiAVObject*, void**);
using WaitFn = void (*)(Buffer*, bool);
TraverseFn traverse{};
WaitFn waitBuffer{};
bool childByChild{};
REL::Trampoline trampoline{ "FusionFixes_ShapeBatch" };
thread_local bool unpacking{};
thread_local std::vector<Buffer*> asked;
std::atomic<std::uint64_t> models{}, buffers{}, microseconds{};

// The builder only stores the buffers in its shape after a wait, and the worker reports the model when the last call for it
// returns: until then nothing else sees the shapes, and the load task holds them.
void WaitShape(Buffer* buffer, bool escalate)
{
    if (!unpacking || escalate || !buffer) return waitBuffer(buffer, escalate);
    asked.push_back(buffer);
}

unsigned Unpack(RE::NiAVObject* object, void** task)
{
    unpacking = true;
    const auto result = traverse(object, task);
    unpacking = false;
    // 1 ends the worker's walk early.
    if (childByChild && result != 1) {
        const auto* model = object ? object->parent : nullptr;
        if (!object || (model && !LastChild(std::span{ model->children.data(), model->children.capacity() }, object))) return result;
    }
    if (asked.empty()) return result;
    const auto start = std::chrono::steady_clock::now();
    for (auto* buffer : asked) waitBuffer(buffer, false);
    const auto waited = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - start).count();
    const auto allBuffers = buffers.fetch_add(asked.size(), std::memory_order_relaxed) + asked.size();
    const auto allMicroseconds = microseconds.fetch_add(waited, std::memory_order_relaxed) + waited;
    asked.clear();
    if (const auto count = models.fetch_add(1, std::memory_order_relaxed) + 1; count == 1 || count % 1024 == 0)
        spdlog::info("shape batching: {} models with {} buffers waited {} ms", count, allBuffers, allMicroseconds / 1000);
    return result;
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
    const auto plain = REL::Relocation<std::uintptr_t>{ BuildTriShapeData }.address() + (*og ? 0xFD2 : 0xF0D);
    const auto merged = REL::Relocation<std::uintptr_t>{ BuildMergeInstancedTriShapeData }.address() + (*og ? 0x9A2 : 0xA9F);
    const auto wait = REL::Relocation<std::uintptr_t>{ WaitBufferUntilReady }.address();
    if (!Calls(worker, visit) || !Calls(plain, wait) || !Calls(plain + 11, wait) || !Calls(merged, wait) || !Calls(merged + 11, wait)) {
        spdlog::warn("{} unchanged: unexpected unpacker or buffer wait site", name);
        return;
    }
    traverse = reinterpret_cast<TraverseFn>(visit);
    waitBuffer = reinterpret_cast<WaitFn>(wait);
    childByChild = *og;
    trampoline.create(128);
    for (const auto site : { plain, plain + 11, merged, merged + 11 })
        trampoline.write_call<5>(site, &WaitShape);
    trampoline.write_call<5>(worker, &Unpack);
    spdlog::info("{}: installed for combined scenery workers", name);
}
}
