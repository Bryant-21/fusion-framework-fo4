#include "fusionframework/Game.h"
#include "HavokWorkers.h"
#include "HavokWorkersRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <bit>

namespace fusionfixes::havokworkers {
    namespace {
        using InitMTSystem = void (*)(std::byte*, std::uint32_t*, bool);

        constexpr std::size_t kQueueThreads = 0x10;
        constexpr std::size_t kThreadPool = 0x30;
        constexpr std::size_t kPoolWorkers = 0x34;
        // mov dword [rax+34h], 4
        constexpr std::array<std::uint8_t, 7> kStockCount{ 0xC7, 0x40, 0x34, kStock, 0, 0, 0 };

        std::array<std::uintptr_t, 1> g_original{};
        std::uint32_t g_wanted = 0;

        // Those this process may run on: a game held to some cores (Process Lasso, start /affinity) has only those.
        std::uint32_t PhysicalCores()
        {
            DWORD length = 0;
            ::GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &length);
            std::vector<std::byte> buffer(length);
            const auto info = [&](std::size_t at) { return reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buffer.data() + at); };
            if (!length || !::GetLogicalProcessorInformationEx(RelationProcessorCore, info(0), &length)) return 0;
            DWORD_PTR process = 0, system = 0;
            const bool held = ::GetActiveProcessorGroupCount() == 1 && ::GetProcessAffinityMask(::GetCurrentProcess(), &process, &system);
            std::uint32_t cores = 0;
            for (DWORD at = 0; at < length; at += info(at)->Size)
                cores += !held || (info(at)->Processor.GroupMask[0].Mask & process) != 0;
            return cores;
        }

        void Init(std::byte* a_system, std::uint32_t* a_owner, bool a_largerBuffers)
        {
            reinterpret_cast<InitMTSystem>(g_original[0])(a_system, a_owner, a_largerBuffers);
            auto* pool = *reinterpret_cast<std::byte**>(a_system + kThreadPool);
            if (!pool) return;
            auto& count = *reinterpret_cast<std::uint32_t*>(pool + kPoolWorkers);
            const auto queue = *reinterpret_cast<const std::int32_t*>(a_system + kQueueThreads);
            const auto cores = PhysicalCores();
            if (count == kStock) count = Workers(g_wanted, queue, cores);
            spdlog::info("physics threads: {} (the game's: {}; {} cores, iNumThreads:HAVOK {})", count, kStock, cores, queue);
        }
    }

    void Install(std::uint32_t a_wanted)
    {
        if (a_wanted <= kStock) return;
        const auto og = VerifiedRuntime("physics threads");
        if (!og) return;
        using namespace fusionframework::ids;
        const auto init = REL::Relocation<std::uintptr_t>{ Physics::InitMTSystem }.address();
        if (!VerifySite("physics threads", init + (*og ? Physics::kWorkersOg : Physics::kWorkersAe), kStockCount)) return;
        g_wanted = a_wanted;
        if (!Detour("physics threads", std::array{ init }, std::array{ reinterpret_cast<std::uintptr_t>(&Init) }, g_original))
            spdlog::warn("physics threads: not installed; the game keeps its {}", kStock);
    }
}
