#include "fusionframework/Game.h"
#include "ScaleformHeap.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::scaleformheap
{
    namespace
    {
        constexpr std::string_view kFeature = "Scaleform heap";
        // mov eax, 0FFFFFFFFh; cmp r12, rax: the search's "no free pages" answer is a 64-bit -1, so this never matches. A full
        // 128 MB segment then hands out the page in front of it and marks that page in its page map, far outside the map.
        constexpr std::array<std::uint8_t, 8> kStock{ 0xB8, 0xFF, 0xFF, 0xFF, 0xFF, 0x4C, 0x3B, 0xE0 };
        // cmp r12, -1, as in 1.10.984 and later: the next segment is tried, then a new one is reserved.
        constexpr std::array<std::uint8_t, 8> kFixed{ 0x49, 0x83, 0xFC, 0xFF, 0x0F, 0x1F, 0x40, 0x00 };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og || !*og)
            return;
        using namespace fusionframework::ids::ScaleformHeap;
        const auto site = REL::Relocation<std::uintptr_t>{ SegmentAllocOg }.address() + kNotFoundTestOffsetOg;
        if (!VerifySite(kFeature, site, kStock))
            return;
        if (!REL::WriteSafe(site, kFixed.data(), kFixed.size())) {
            spdlog::error("{} unchanged: could not write the check", kFeature);
            return;
        }
        spdlog::info("{}: a full segment is left for a new one", kFeature);
    }
}
