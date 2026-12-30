#include "fusionframework/Game.h"
#include "StartOrder.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"

#include <REL/Trampoline.h>

// While the game starts, its threads link the records of all plugins, one job for each kind of record. People read the extra
// parts of their head parts, but the game only waits for the head parts right after it hands out the job for people. With
// thousands of head parts that job is still running, and a list that is not linked yet holds numbers instead of pointers.
namespace fusionfixes::startorder {
    namespace {
        namespace ids = fusionframework::ids::StartOrder;
        using AddJobFn = void (*)(void*, void*, void*, const char*);

        constexpr std::string_view kFeature = "start order of people";
        constexpr std::ptrdiff_t kPeopleJobOg = 0x3EC;
        constexpr std::ptrdiff_t kPeopleJobAe = 0x452;
        // mov r8d, 2Dh: the job's kind of record.
        constexpr std::array<std::uint8_t, 6> kPeople{ 0x41, 0xB8, 0x2D, 0x00, 0x00, 0x00 };
        constexpr std::int32_t kWaitForLastGroup = 2;

        AddJobFn g_addJob = nullptr;
        REL::Trampoline g_trampoline{ "FusionFixes_StartOrder" };

        // The game's own wait behind this job finds nothing left to wait for and adds nothing.
        void AddPeopleJob(void* a_jobs, void* a_function, void* a_kind, const char* a_name)
        {
            static const REL::Relocation<void (*)(void*, std::int32_t)> insertSyncPoint{ ids::InsertSyncPoint };
            insertSyncPoint(a_jobs, kWaitForLastGroup);
            g_addJob(a_jobs, a_function, a_kind, a_name);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto call = REL::Relocation<std::uintptr_t>{ fusionframework::ids::StartTimes::InitAllForms }.address() + (*og ? kPeopleJobOg : kPeopleJobAe);
        if (!VerifySite(kFeature, call - (*og ? 6 : 13), kPeople))
            return;
        const auto addJob = REL::Relocation<std::uintptr_t>{ ids::AddJob }.address();
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(call), call, addJob)) {
            spdlog::warn("{} unchanged: another plugin has the call at {:X}", kFeature, call);
            return;
        }
        g_trampoline.create(16);
        g_addJob = reinterpret_cast<AddJobFn>(g_trampoline.write_call<5>(call, &AddPeopleJob));
        spdlog::info("{}: people wait until all head parts are ready", kFeature);
    }
}
