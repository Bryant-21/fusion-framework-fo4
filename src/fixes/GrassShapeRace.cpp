#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "GrassShapeRace.h"
#include "GrassShapeRaceRules.h"
#include "PatchRuntime.h"

#include <atomic>
#include <condition_variable>
#include <intrin.h>
#include <mutex>

#include "fusionframework/Task.h"

// A grid shift attaches new cells, whose grass AddCellGrassTask builds on an IO thread, then RemoveCellGrass removes
// the old cells' grass on the main thread. Both use one shape per grass type and 12x12 cells: LoadGrassType hands the
// build a raw shape, and a removal that empties it destroys it while the build still adds instances (crash in
// AddCellGrass after the shape's AddInstances).
//
// A build also grows its cell's list of grass groups while the main thread appends queued groups to the same list. Only
// the main thread takes the queue's lock, so both can free the old block, or one writes into the block the other freed.
namespace fusionfixes::grassrace {
namespace {
using AddCellGrassFn = void (*)(void*, RE::TESObjectCELL*, const volatile bool*);
using RemoveCellGrassFn = void (*)(void*, RE::TESObjectCELL*);
using GroupList = RE::BSTArray<std::uint32_t>;
using DoneAddingInstancesFn = void (*)(const std::byte*, GroupList*);

struct QueuedGroup
{
    void* shape;
    void* group;
    GroupList* list;
};
static_assert(sizeof(QueuedGroup) == 0x18);

constexpr std::array<std::uint8_t, 11> kAddEntry{ 0x4C, 0x8B, 0xDC, 0x4D, 0x89, 0x43, 0x18, 0x49, 0x89, 0x53, 0x10 };
constexpr std::array<std::uint8_t, 10> kRemoveEntryOg{ 0x48, 0x89, 0x54, 0x24, 0x10, 0x53, 0x55, 0x56, 0x41, 0x55 };
constexpr std::array<std::uint8_t, 10> kRemoveEntryAe{ 0x48, 0x8B, 0xC4, 0x48, 0x89, 0x50, 0x10, 0x56, 0x41, 0x55 };
// HandleQueuedLoadedAreaShift's one RemoveCellGrass call (e8 rel32).
constexpr std::uintptr_t kShiftCallOg = 0x3FA;
constexpr std::uintptr_t kShiftCallAe = 0x67A;
constexpr std::array<std::uint8_t, 14> kDoneEntryOg{ 0x4C, 0x8B, 0xDC, 0x53, 0x48, 0x83, 0xEC, 0x60, 0x8B, 0x81, 0xA0, 0x01, 0x00, 0x00 };
constexpr std::array<std::uint8_t, 14> kDoneEntryAe{ 0x4C, 0x8B, 0xDC, 0x53, 0x48, 0x83, 0xEC, 0x60, 0x49, 0x89, 0x73, 0x10, 0x48, 0x8B };
// BSMultiStreamInstanceTriShape, the same on OG, NG and AE.
constexpr std::ptrdiff_t kInstancesPerGroup = 0x18C;
constexpr std::ptrdiff_t kInstanceCount = 0x1A0;

AddCellGrassFn addOriginal{};
RemoveCellGrassFn removeOriginal{};
DoneAddingInstancesFn doneOriginal{};
const RE::BSTArray<QueuedGroup>* attachQueue{};
volatile long* attachQueueLock{};
std::uintptr_t shiftReturn{};
void* grassManager{};

std::mutex lock;
std::condition_variable removalDone;
Book<RE::TESObjectCELL*> book;
// Set by a finished build that left removals waiting; the ticker in Install runs Drain on the next tick, never in the frame
// that set it, and Drain takes a few removals per tick so a big grid shift does not land in one frame.
std::atomic_bool drainWanted{};
constexpr int kRemovalsPerTick = 3;

std::size_t SlotOfCell(RE::TESObjectCELL* cell) { return SlotOf(cell->GetDataX(), cell->GetDataY()); }

static_assert(std::to_underlying(RE::EXTRA_DATA_TYPE::kCellGrassData) == 0xA7);
// The cell destructor calls RemoveCellGrass only when ExtraCellGrassData's handle array (+0x18, size +0x28) is not
// empty, so only such a cell may wait in the list: its destructor's removal takes it out before it is freed.
bool HasGrass(const RE::TESObjectCELL* cell)
{
    const auto* extra = cell->extraList ? cell->extraList->GetByType(RE::EXTRA_DATA_TYPE::kCellGrassData) : nullptr;
    return extra && *reinterpret_cast<const std::uint32_t*>(reinterpret_cast<const std::byte*>(extra) + 0x28) != 0;
}

bool CallsTarget(std::uintptr_t site, std::uintptr_t target)
{
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(site);
    std::int32_t displacement = 0;
    std::memcpy(&displacement, bytes + 1, sizeof(displacement));
    return bytes[0] == 0xE8 && site + 5 + displacement == target;
}

void FinishRemoval(std::size_t slot)
{
    {
        const std::scoped_lock guard{ lock };
        book.EndRemoval(slot);
    }
    removalDone.notify_all();
}

// Main thread (F4SE task).
void Drain()
{
    drainWanted = false;
    const auto next = [] {
        const std::scoped_lock guard{ lock };
        return book.NextDrainable();
    };
    const auto run = [](const Book<RE::TESObjectCELL*>::Removal& removal) {
        removeOriginal(grassManager, removal.cell);
        FinishRemoval(removal.slot);
    };
    if (DrainSome(kRemovalsPerTick, next, run)) drainWanted = true;
}

// IO threads (AddCellGrassTask) and the main thread (cell attach). Waits only on a removal already running, which
// never waits on a build, so it cannot deadlock.
void AddCellGrass(void* manager, RE::TESObjectCELL* cell, const volatile bool* cancel)
{
    if (*cancel) return addOriginal(manager, cell, cancel);
    const auto slot = SlotOfCell(cell);
    {
        std::unique_lock guard{ lock };
        removalDone.wait(guard, [&] { return !book.AddMustWait(slot); });
        book.BeginAdd(cell, slot);
    }
    addOriginal(manager, cell, cancel);
    const std::scoped_lock guard{ lock };
    if (book.EndAdd(slot)) drainWanted = true;
}

// Main thread: grid shift, interior load, RemoveAllGrass, cell destructor. Only the grid shift's call is put off.
void RemoveCellGrass(void* manager, RE::TESObjectCELL* cell)
{
    const bool deferrable = reinterpret_cast<std::uintptr_t>(_ReturnAddress()) == shiftReturn && HasGrass(cell);
    const auto slot = SlotOfCell(cell);
    {
        const std::scoped_lock guard{ lock };
        grassManager = manager;
        if (book.Defer(cell, slot, deferrable)) return;
        book.BeginRemoval(cell, slot);
    }
    removeOriginal(manager, cell);
    FinishRemoval(slot);
}

// The engine's own spin lock, taken the way the engine takes it.
struct AttachQueueGuard
{
    AttachQueueGuard()
    {
        for (int tries = 0; _InterlockedCompareExchange(attachQueueLock, 1, 0) != 0; ++tries) ::Sleep(tries < 10000 ? 0 : 1);
    }
    ~AttachQueueGuard() { _InterlockedExchange(attachQueueLock, 0); }
    AttachQueueGuard(const AttachQueueGuard&) = delete;
    AttachQueueGuard& operator=(const AttachQueueGuard&) = delete;
};

// The thread that builds the grass. The engine's own resize, which takes no lock, then finds the room already there. The
// guard ends before the original runs: that takes the same lock for every group it queues.
void DoneAddingInstances(const std::byte* shape, GroupList* list)
{
    const auto instances = *reinterpret_cast<const std::uint32_t*>(shape + kInstanceCount);
    const auto perGroup = *reinterpret_cast<const std::uint32_t*>(shape + kInstancesPerGroup);
    {
        const AttachQueueGuard guard;
        list->reserve(RoomForGroups(*attachQueue, list, list->size(), instances / perGroup));
    }
    doneOriginal(shape, list);
}

void InstallGroupLists(bool og)
{
    const auto done = REL::Relocation<std::uintptr_t>{ fusionframework::ids::GrassRace::DoneAddingInstances }.address();
    if (!VerifySite("grass group lists", done, og ? kDoneEntryOg : kDoneEntryAe)) return;
    attachQueue = REL::Relocation<const RE::BSTArray<QueuedGroup>*>{ fusionframework::ids::GrassRace::GroupAttachQueue }.get();
    attachQueueLock = REL::Relocation<volatile long*>{ fusionframework::ids::GrassRace::GroupAttachQueueLock }.get();
    if (fusionframework::hooks::Install(
            fusionframework::hooks::Hook{ done, reinterpret_cast<void*>(&DoneAddingInstances), reinterpret_cast<void**>(&doneOriginal) },
            "grass group lists"))
        spdlog::info("grass group lists installed: a build makes room in its cell's list under the attach queue's lock");
}
}

bool Install()
{
    const auto runtime = VerifiedRuntime("grass shape race");
    if (!runtime || !F4SE::GetTaskInterface()) return false;
    const bool og = *runtime;
    InstallGroupLists(og);
    const auto add = REL::Relocation<std::uintptr_t>{ fusionframework::ids::GrassRace::AddCellGrass }.address();
    const auto remove = REL::Relocation<std::uintptr_t>{ fusionframework::ids::GrassRace::RemoveCellGrass }.address();
    const auto shiftCall = REL::Relocation<std::uintptr_t>{ fusionframework::ids::GrassRace::HandleQueuedLoadedAreaShift }.address() +
                           (og ? kShiftCallOg : kShiftCallAe);
    if (!VerifySite("grass shape race", add, kAddEntry) || !VerifySite("grass shape race", remove, og ? kRemoveEntryOg : kRemoveEntryAe))
        return false;
    if (!CallsTarget(shiftCall, remove)) {
        spdlog::warn("grass shape race unchanged: no RemoveCellGrass call at {:X}", shiftCall);
        return false;
    }
    shiftReturn = shiftCall + 5;
    const std::array hooks{
        fusionframework::hooks::Hook{ add, reinterpret_cast<void*>(&AddCellGrass), reinterpret_cast<void**>(&addOriginal) },
        fusionframework::hooks::Hook{ remove, reinterpret_cast<void*>(&RemoveCellGrass), reinterpret_cast<void**>(&removeOriginal) },
    };
    if (!fusionframework::hooks::Install(hooks, "grass shape race")) return false;
    fusionframework::task::Every(std::chrono::milliseconds(16), [] { return drainWanted.load(); }, Drain);
    spdlog::info("grass shape race installed: a grid shift's grass removal waits for the grass builds in its 12x12 group");
    return true;
}
}
