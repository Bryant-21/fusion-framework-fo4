#include "fusionframework/Game.h"
#include "StreamerColdList.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

namespace fusionfixes::coldlist
{
    namespace
    {
        REL::Trampoline g_trampoline{ "FusionFixes_StreamerColdList" };
    }

    void Install(bool a_enabled)
    {
        if (!a_enabled)
            return;
        const auto runtime = VerifiedRuntime("streamer cold list");
        if (!runtime)
            return;
        const bool og = *runtime;
        using namespace fusionframework::ids::StreamerColdList;
        const auto base = og ? REL::Relocation<std::uintptr_t>{ RE::ID::BSSystemFileStreamer::GetEntry }.address() :
            REL::Relocation<std::uintptr_t>{ fusionframework::ids::StreamerSlots::RunControl }.address();
        const auto scan = base + (og ? kScanOgOffset : kScanAeOffset);
        const auto head = base + (og ? kHeadOgOffset : kHeadAeOffset);
        if (!VerifySite("streamer cold-list scan", scan, og ? kScanOg : kScanAe) ||
            !VerifySite("streamer hot-list removal", head, og ? kHeadOg : kHeadAe))
            return;
        g_trampoline.create(64);
        auto* stub = static_cast<std::uint8_t*>(g_trampoline.allocate(26));
        const auto code = ScanStub(og, scan + 7);
        std::memcpy(stub, code.data(), code.size());
        g_trampoline.write_jmp<5>(scan, reinterpret_cast<std::uintptr_t>(stub));
        // Only the singleton path skips the stale head assignment; normal clock rotation stays intact.
        if (!REL::WriteSafe(head + 8, &kSkipDetachedHead, 1)) {
            spdlog::warn("streamer hot-list removal patch failed");
            return;
        }
        spdlog::info("streamer cold-list scan and singleton removal fixed");
    }
}
