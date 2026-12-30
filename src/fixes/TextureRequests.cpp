#include "fusionframework/Game.h"
#include "TextureRequests.h"

#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "TextureRequestsRules.h"
#include "../GameIDs.h"

#include <REL/Trampoline.h>

#include <utility>

namespace fusionfixes::texturerequests
{
    namespace
    {
        namespace ids = fusionframework::ids::TextureRequests;

        constexpr std::string_view kFeature = "texture requests";

        using NextFree_t = std::byte* (*)(std::byte*);
        using Construct_t = std::byte* (*)(std::byte*, bool);
        NextFree_t g_nextFree = nullptr;
        Construct_t g_construct = nullptr;
        std::uint32_t g_listOffset = 0;
        std::uint8_t g_handle = 0;
        REL::Trampoline g_trampoline{ "FusionFixes_TextureRequests" };

        // The game clears both when a request is finished.
        bool InUse(const std::byte* a_request)
        {
            const auto* fields = reinterpret_cast<void* const*>(a_request + g_handle);
            return fields[0] || fields[1];
        }

        std::byte* NextFree(std::byte* a_list)
        {
            if (auto* request = g_nextFree(a_list))
                return request;
            if (reinterpret_cast<const RE::BSThread*>(a_list - g_listOffset)->threadID != ::GetCurrentThreadId())
                return nullptr;
            static std::vector<std::byte*> extra;
            static std::uint32_t given = 0;
            // false: the game leaves it alone when it is finished instead of adding it to its own list.
            auto* request = TakeExtra(extra, InUse, [] { return g_construct(new std::byte[g_handle + ids::kSizeAfterHandle]{}, false); });
            if (!request) {
                static bool said = false;
                if (!std::exchange(said, true))
                    spdlog::warn("{}: all {} extra ones are in use too, the texture thread waits", kFeature, kMaxExtra);
            } else if (++given <= 5 || given % 500 == 0) {
                spdlog::info("{}: none left and the texture thread needs one itself, it gets an extra one; {} so far, {} made", kFeature, given, extra.size());
            }
            return request;
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto request = REL::Relocation<std::uintptr_t>{ ids::Request }.address();
        const auto nextFree = REL::Relocation<std::uintptr_t>{ ids::NextFree }.address();
        const auto call = request + ids::kRetryCall;
        g_handle = REX::FModule::GetExecutingModule().GetFileVersion() == REL::Version(1, 11, 240, 0) ? ids::kHandle240 : ids::kHandle;
        const auto layout = *og ? std::array<std::uint8_t, 7>{ 0x48, 0x8D, 0x8F, g_handle } :
                                  std::array<std::uint8_t, 7>{ 0x48, 0xC7, 0x87, static_cast<std::uint8_t>(g_handle - 0x10) };
        if (!VerifySite(kFeature, request + ids::kListLoad, *og ? std::array<std::uint8_t, 3>{ 0x48, 0x8D, 0x8D } : std::array<std::uint8_t, 3>{ 0x49, 0x8D, 0x8E }) ||
            !VerifySite(kFeature, request + ids::kLayout, layout))
            return;
        if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(call), call, nextFree)) {
            spdlog::warn("{} unchanged: {:X} does not hold the expected call", kFeature, call);
            return;
        }
        std::memcpy(&g_listOffset, reinterpret_cast<const void*>(request + ids::kListLoad + 3), sizeof(g_listOffset));
        g_nextFree = reinterpret_cast<NextFree_t>(nextFree);
        g_construct = reinterpret_cast<Construct_t>(REL::Relocation<std::uintptr_t>{ ids::Construct }.address());
        g_trampoline.create(32);
        g_trampoline.write_call<5>(call, &NextFree);
        spdlog::info("{}: the texture thread never waits for itself", kFeature);
    }
}
