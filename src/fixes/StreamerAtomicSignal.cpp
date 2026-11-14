#include "fusionframework/Game.h"
#include "StreamerAtomicSignal.h"
#include "PatchRuntime.h"
#include "../GameIDs.h"

namespace fusionfixes::atomicsignal
{
    void Install(bool a_enabled)
    {
        if (!a_enabled)
            return;
        const auto runtime = VerifiedRuntime("streamer atomic signal");
        if (!runtime)
            return;
        using namespace fusionframework::ids::StreamerAtomicSignal;
        const auto site = REL::Relocation<std::uintptr_t>{ RunPhysicalRead }.address() + (*runtime ? kSignalOgOffset : kSignalAeOffset);
        if (!VerifySite("streamer atomic signal", site, *runtime ? kSignalOg : kSignalAe))
            return;
        // EAX is dead here; the following TEST overwrites flags before either path uses them.
        const auto bytes = SignalPatch(*runtime);
        if (REL::WriteSafe(site, bytes.data(), bytes.size()))
            spdlog::info("streamer read-completion increment made atomic");
        else
            spdlog::warn("streamer read-completion patch failed");
    }
}
