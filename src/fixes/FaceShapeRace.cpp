#include "fusionframework/Game.h"

#include "../GameIDs.h"
#include "FaceShapeRace.h"
#include "PatchRuntime.h"

#include <REL/Trampoline.h>

#include <mutex>

// One table holds the strength of the face bone sliders of every NPC, and the game edits it without a lock. NPC data is
// copied and freed on several threads while a save or a cell loads. Two edits at once leave a chain that ends in null
// instead of the table's end mark, and the next search of that chain crashes.
namespace fusionfixes::faceshaperace {
namespace {
using GetFn = float (*)(const RE::TESNPC*);
using SetFn = void (*)(const RE::TESNPC*, float);
using EraseFn = bool (*)(void*, const RE::TESNPC* const*);
using InsertFn = bool (*)(void*, const RE::TESNPC* const*, const float*, void*);

constexpr std::array<std::uint8_t, 9> kGetEntry{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xD9 };
constexpr std::array<std::uint8_t, 14> kSetEntryOg{ 0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x10, 0x53, 0x48, 0x83, 0xEC, 0x40, 0x45, 0x33, 0xC0 };
constexpr std::array<std::uint8_t, 24> kEraseEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57, 0x48,
    0x83, 0xEC, 0x20, 0x48, 0x8B, 0xFA, 0x48, 0x8B, 0xD9, 0x48, 0x8B, 0x12 };
constexpr std::array<std::uint8_t, 24> kInsertEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x57,
    0x41, 0x54, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x49, 0x8B };

// On 1.10.163 ClearData ends with its own copy of the erase: the key's hash, then the search.
constexpr std::ptrdiff_t kClearEraseOg = 0x349;
constexpr std::ptrdiff_t kClearHashCallOg = 0x354;
constexpr std::ptrdiff_t kClearSearchOg = 0x359;
constexpr std::array<std::uint8_t, 28> kClearEraseBytesOg{
    0x48, 0x8D, 0x4C, 0x24, 0x30,              // lea rcx, [rsp+0x30]
    0x45, 0x33, 0xC0,                          // xor r8d, r8d
    0x48, 0x8B, 0xD7,                          // mov rdx, rdi (the NPC)
    0xE8, 0xC7, 0x15, 0x56, 0x01,              // call BSCRC32::GenerateCRC
    0x48, 0x8B, 0x15, 0x20, 0x61, 0x16, 0x03,  // mov rdx, [the table's entries]
    0x48, 0x85, 0xD2,                          // test rdx, rdx
    0x74, 0x76                                 // jz end
};
constexpr std::array<std::uint8_t, 7> kClearSkipSearchOg{ 0xE9, 0x7D, 0x00, 0x00, 0x00, 0x66, 0x90 };  // jmp end

GetFn getOriginal{};
SetFn setOriginal{};
EraseFn eraseOriginal{};
InsertFn insertOriginal{};
REL::Trampoline trampoline{ "FusionFixes_FaceShapeRace" };
// Recursive: a new entry can need memory, and with little left the game then unloads a cell and frees its NPCs here.
std::recursive_mutex table;

float Get(const RE::TESNPC* npc)
{
    const std::scoped_lock guard{ table };
    return getOriginal(npc);
}

void SetOg(const RE::TESNPC* npc, float strength)
{
    const std::scoped_lock guard{ table };
    setOriginal(npc, strength);
}

// 1 is what an NPC without an entry has, so setting it erases.
void EraseClearedOg(std::uint32_t*, const RE::TESNPC* npc, std::uint32_t) { SetOg(npc, 1.0F); }

bool EraseAe(void* entries, const RE::TESNPC* const* npc)
{
    const std::scoped_lock guard{ table };
    return eraseOriginal(entries, npc);
}

bool InsertAe(void* entries, const RE::TESNPC* const* npc, const float* strength, void* previous)
{
    const std::scoped_lock guard{ table };
    return insertOriginal(entries, npc, strength, previous);
}

template <class F>
fusionframework::hooks::Hook MakeHook(std::uintptr_t address, F* detour, F** original)
{
    return { address, reinterpret_cast<void*>(detour), reinterpret_cast<void**>(original) };
}

bool InstallOg(std::uintptr_t get)
{
    const auto set = REL::Relocation<std::uintptr_t>{ RE::ID::TESNPC::SetFacialBoneMorphIntensity }.address();
    const auto clear = REL::Relocation<std::uintptr_t>{ fusionframework::ids::FaceShapeRace::ClearData }.address();
    if (!VerifySite("face shape race", set, kSetEntryOg) || !VerifySite("face shape race", clear + kClearEraseOg, kClearEraseBytesOg))
        return false;
    const std::array hooks{ MakeHook(get, &Get, &getOriginal), MakeHook(set, &SetOg, &setOriginal) };
    if (!fusionframework::hooks::Install(hooks, "face shape race")) return false;
    trampoline.create(16);
    trampoline.write_call<5>(clear + kClearHashCallOg, &EraseClearedOg);
    return REL::WriteSafe(clear + kClearSearchOg, kClearSkipSearchOg.data(), kClearSkipSearchOg.size());
}

bool InstallAe(std::uintptr_t get)
{
    const auto erase = REL::Relocation<std::uintptr_t>{ fusionframework::ids::FaceShapeRace::Erase }.address();
    const auto insert = REL::Relocation<std::uintptr_t>{ fusionframework::ids::FaceShapeRace::Insert }.address();
    if (!VerifySite("face shape race", erase, kEraseEntryAe) || !VerifySite("face shape race", insert, kInsertEntryAe)) return false;
    const std::array hooks{ MakeHook(get, &Get, &getOriginal), MakeHook(erase, &EraseAe, &eraseOriginal),
        MakeHook(insert, &InsertAe, &insertOriginal) };
    return fusionframework::hooks::Install(hooks, "face shape race");
}
}

bool Install()
{
    const auto og = VerifiedRuntime("face shape race");
    if (!og) return false;
    const auto get = REL::Relocation<std::uintptr_t>{ RE::ID::TESNPC::GetFacialBoneMorphIntensity }.address();
    if (!VerifySite("face shape race", get, kGetEntry) || !(*og ? InstallOg(get) : InstallAe(get))) return false;
    spdlog::info("face shape race installed: one thread at a time edits the table of the NPCs' face bone sliders");
    return true;
}
}
