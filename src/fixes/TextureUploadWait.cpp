#include "fusionframework/Game.h"
#include "TextureUploadWait.h"

#include "PatchRuntime.h"
#include "TextureUploadWaitRules.h"
#include "../GameIDs.h"

#include <atomic>
#include <utility>

namespace fusionfixes::textureuploadwait
{
    namespace
    {
        constexpr std::string_view kFeature = "texture upload wait";
        // The game waits without a limit. Here an upload that takes longer waits again, and a lost signal costs this much.
        constexpr DWORD kRecheckMs = 100;
        constexpr unsigned kStuckWaits = 50;

        // The function up to its jump to WaitForSingleObjectEx: the counter at +30h, the event at +20h.
        constexpr std::array<std::uint8_t, 27> kEntryOg{ 0x48, 0x85, 0xC9, 0x74, 0x1A, 0x83, 0x79, 0x30, 0x00, 0x76, 0x14, 0x48, 0x8B, 0x49, 0x20,
            0x45, 0x33, 0xC0, 0x83, 0xCA, 0xFF, 0x48, 0x8B, 0x09, 0x48, 0xFF, 0x25 };
        constexpr std::array<std::uint8_t, 29> kEntryAe{ 0x48, 0x85, 0xC9, 0x74, 0x1C, 0x83, 0x79, 0x30, 0x00, 0x76, 0x16, 0x48, 0x8B, 0x49, 0x20,
            0x45, 0x33, 0xC0, 0xBA, 0xFF, 0xFF, 0xFF, 0xFF, 0x48, 0x8B, 0x09, 0x48, 0xFF, 0x25 };

        std::array<std::uintptr_t, 1> g_original{};

        class Upload
        {
        public:
            explicit Upload(const std::byte* a_texture) : texture(a_texture), firstEvent(Event()) {}

            std::uint32_t Pending() const { return Field<std::uint32_t>(0x30); }
            std::uint32_t References() const { return Field<std::uint32_t>(0x34); }

            bool WaitForEvent()
            {
                result = ::WaitForSingleObjectEx(*Event(), kRecheckMs, FALSE);
                if (result != WAIT_TIMEOUT)
                    return true;
                if (++timeouts == kStuckWaits)
                    spdlog::warn("{}: a copy is still open after {} s ({} open requests, {} references, {} event)", kFeature,
                        kStuckWaits * kRecheckMs / 1000, Pending(), References(), EventName());
                return false;
            }

            void Pause()
            {
                if (!std::exchange(reported, true))
                    Report();
                ::Sleep(1);
            }

        private:
            template <class T>
            T Field(std::ptrdiff_t a_offset) const
            {
                return *reinterpret_cast<const volatile T*>(texture + a_offset);
            }

            HANDLE* Event() const { return Field<HANDLE*>(0x20); }
            const char* EventName() const { return Event() == firstEvent ? "same" : "another"; }

            void Report() const
            {
                static std::atomic_uint total{};
                if (const auto count = ++total; count <= 5 || count % 50 == 0)
                    spdlog::info("{}: woken before the copy was done, keeps waiting (wait result {:#x}, {} open requests, {} event); {} so far", kFeature,
                        result, Pending(), EventName(), count);
            }

            const std::byte* texture;
            HANDLE* firstEvent;
            DWORD result = WAIT_OBJECT_0;
            unsigned timeouts = 0;
            bool reported = false;
        };

        void WaitTextureUntilReady(const std::byte* a_texture)
        {
            if (!a_texture)
                return;
            Upload upload{ a_texture };
            WaitUntilCopied(upload);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto target = REL::Relocation<std::uintptr_t>{ fusionframework::ids::TextureUploadWait::WaitTextureUntilReady }.address();
        if (!VerifySite(kFeature, target, *og ? std::span<const std::uint8_t>{ kEntryOg } : std::span<const std::uint8_t>{ kEntryAe }))
            return;
        if (Detour(kFeature, std::array{ target }, std::array{ reinterpret_cast<std::uintptr_t>(&WaitTextureUntilReady) }, g_original))
            spdlog::info("{}: a texture's pixels stay until the graphics thread has copied them", kFeature);
    }
}
