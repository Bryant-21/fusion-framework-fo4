#include "fusionframework/Game.h"
#include "EnableParentRace.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"

#include <REL/Trampoline.h>

#include <atomic>
#include <cstring>

// While the game starts, one thread links the objects of all indoor cells and another those of all outdoor cells. Both add
// children to the lists of enable parents they share, above all the player, and nothing keeps them apart: one can lose the
// other's child, or both make the list. The parent's own lock now covers the whole step. The game takes it inside this step
// already, always after the child's, so the order of the locks stays.
namespace fusionfixes::enableparent {
    namespace {
        namespace ids = fusionframework::ids::EnableParent;
        using Handle = std::uint32_t;

        constexpr std::string_view kFeature = "enable parent lists";

        std::array<std::uintptr_t, 1> g_original{};
        std::uintptr_t g_createHandle = 0;
        std::atomic_uint64_t g_added{ 0 };
        std::atomic_uint64_t g_waited{ 0 };
        std::atomic_uint64_t g_logged{ 0 };

        void AddEnableStateChild(RE::ExtraDataList* a_parent, const Handle* a_child)
        {
            const auto original = reinterpret_cast<void (*)(RE::ExtraDataList*, const Handle*)>(g_original[0]);
            if (*a_child == 0)
                return original(a_parent, a_child);
            auto& lock = a_parent->extraRWLock;
            ++g_added;
            if (!lock.try_lock_write()) {
                ++g_waited;
                lock.lock_write();
            }
            original(a_parent, a_child);
            lock.unlock_write();
        }

        // 1.10.984 and later have the step a second time inside ExtraDataList::InitItem, behind the call that makes the child's
        // handle. Its child is added here; no handle makes the game leave its own copy out.
        void AddWithNewHandle(Handle* a_out, RE::TESObjectREFR* a_child, RE::TESObjectREFR* a_parent)
        {
            reinterpret_cast<Handle* (*)(Handle*, RE::TESObjectREFR*)>(g_createHandle)(a_out, a_child);
            AddEnableStateChild(a_parent->extraList.get(), a_out);
            *a_out = 0;
        }

        REL::Trampoline g_trampoline{ "FusionFixes_EnableParent" };

        constexpr std::ptrdiff_t kHandleCall = 0x66B;
        // mov rdx, rbx; lea rcx, [rbp-18h]; call
        constexpr std::array<std::uint8_t, 8> kBeforeCall{ 0x48, 0x8B, 0xD3, 0x48, 0x8D, 0x4D, 0xE8, 0xE8 };
        // rdi holds the parent (mov r12, [rdi+100h]) up to where a null handle leaves the copy.
        constexpr std::array<std::uint8_t, 50> kAfterCall{ 0x48, 0x8B, 0x45, 0xF8, 0x65, 0x4C, 0x8B, 0x34, 0x25, 0x58, 0x00, 0x00, 0x00, 0x4C, 0x8B, 0xA7,
            0x00, 0x01, 0x00, 0x00, 0x49, 0x8B, 0x1C, 0xC6, 0xB8, 0xC0, 0x09, 0x00, 0x00, 0x8B, 0x34, 0x03, 0xC7, 0x04, 0x03, 0x5E, 0x00, 0x00, 0x00,
            0x8B, 0x5D, 0xE8, 0x85, 0xDB, 0x0F, 0x84, 0x03, 0x01, 0x00, 0x00 };

        constexpr std::array<std::uint8_t, 24> kEntryOg{ 0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x7C, 0x24, 0x20,
            0x41, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x44, 0x8B, 0x05 };
        constexpr std::array<std::uint8_t, 17> kEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x18, 0x56, 0x41, 0x56, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x20, 0x44,
            0x8B, 0x05 };

        bool CallsTarget(std::uintptr_t a_site, std::uintptr_t a_target)
        {
            std::int32_t displacement = 0;
            std::memcpy(&displacement, reinterpret_cast<const void*>(a_site + 1), sizeof(displacement));
            return a_site + 5 + displacement == a_target;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto entry = REL::Relocation<std::uintptr_t>{ ids::AddEnableStateChild }.address();
        if (!VerifySite(kFeature, entry, *og ? std::span<const std::uint8_t>{ kEntryOg } : kEntryAe))
            return;
        std::uintptr_t call = 0;
        if (!*og) {
            call = REL::Relocation<std::uintptr_t>{ ids::InitItem }.address() + kHandleCall;
            g_createHandle = REL::Relocation<std::uintptr_t>{ ids::CreateHandle }.address();
            if (!VerifySite(kFeature, call + 1 - kBeforeCall.size(), kBeforeCall) || !VerifySite(kFeature, call + 5, kAfterCall))
                return;
            if (!CallsTarget(call, g_createHandle)) {
                spdlog::warn("{} unchanged: another plugin has the call at {:X}", kFeature, call);
                return;
            }
        }
        if (!Detour(kFeature, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&AddEnableStateChild) }, g_original))
            return;
        if (call) {
            // mov r8, rdi; jmp [rip+0]; the address
            std::array<std::uint8_t, 17> stub{ 0x4C, 0x8B, 0xC7, 0xFF, 0x25 };
            const auto function = reinterpret_cast<std::uintptr_t>(&AddWithNewHandle);
            std::memcpy(stub.data() + 9, &function, sizeof(function));
            g_trampoline.create(64);
            auto* code = g_trampoline.allocate(stub.size());
            std::memcpy(code, stub.data(), stub.size());
            g_trampoline.write_call<5>(call, reinterpret_cast<std::uintptr_t>(code));
        }
        spdlog::info("{}: one thread at a time adds a child to a parent", kFeature);
    }

    void LogTotals()
    {
        const auto added = g_added.load();
        if (added != g_logged.exchange(added))
            spdlog::info("{}: {} children added, {} times another thread was busy with the same parent", kFeature, added, g_waited.load());
    }
}
