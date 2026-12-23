#include "fusionframework/Game.h"

#include "JointAngleWrap.h"
#include "JointAngleWrapRules.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <atomic>
#include <cstring>

namespace fusionfixes::anglewrap {
    namespace {
        REL::Trampoline g_trampoline{ "FusionFixes_JointAngleWrap" };
        // Physics job threads add to it from the stub (lock inc), so it must stay a plain 32-bit word.
        std::atomic<std::uint32_t> g_caught{ 0 };
        static_assert(sizeof(g_caught) == sizeof(std::uint32_t) && std::atomic<std::uint32_t>::is_always_lock_free);
        std::uint32_t g_logged = 0;
    }

    void Install()
    {
        const auto og = VerifiedRuntime("joint angle wrap guard");
        if (!og)
            return;
        if (*og) {
            spdlog::info("joint angle wrap guard skipped: 1.10.163 leaves the loop on an infinite or NaN angle");
            return;
        }
        using namespace fusionframework::ids;
        const auto function = REL::Relocation<std::uintptr_t>{ Physics::BuildJacobiansNotContact }.address();
        g_trampoline.create(kLoops.size() * 96);
        std::size_t installed = 0;
        for (std::size_t i = 0; i < kLoops.size(); ++i) {
            const auto branch = function + Physics::kAngleWrapBranches[i];
            const auto exit = branch + kBranchSize;
            if (!VerifySite("joint angle wrap guard", branch - kBranchInLoopEnd, kLoopEnd) ||
                !VerifySite("joint angle wrap guard", exit + kLoops[i].applyTurns, kLoops[i].applyTurnsBytes))
                continue;
            const auto code = GuardStub(kLoops[i].zeroAngle, branch + kLoopHead, exit, reinterpret_cast<std::uintptr_t>(&g_caught));
            auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(code.size()));
            std::memcpy(stub, code.data(), code.size());
            g_trampoline.write_jmp<6>(branch, reinterpret_cast<std::uintptr_t>(stub));
            ++installed;
        }
        spdlog::info("joint angle wrap guard installed at {} of {} loops: an infinite or NaN joint angle becomes 0 instead of freezing the game",
            installed, kLoops.size());
    }

    void LogCaught()
    {
        const auto caught = g_caught.load(std::memory_order_relaxed);
        if (caught == g_logged)
            return;
        g_logged = caught;
        spdlog::warn("joint angle wrap guard: {} infinite or NaN joint angles set to 0 so far this session", caught);
    }
}
