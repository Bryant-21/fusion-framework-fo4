#include "fusionframework/Game.h"
#include "fusionframework/Task.h"
#include "MemoryLog.h"
#include "MemoryLogRules.h"
#include "PatchRuntime.h"
#include "PluginPageCache.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"

#include <atomic>

namespace fusionfixes::memorylog {
    namespace {
        namespace ids = fusionframework::ids;

        constexpr int kSecondsPerLine = 10;

        bool g_installed = false;
        MeshPieces g_pieces;

        bool SwitchedOn() { return fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "devMemoryLog", false); }

        // The streamer and graphics threads write these while they are read here.
        template <class T>
        T Read(const std::byte* a_at) { return *reinterpret_cast<const volatile T*>(a_at); }

        void SeeMeshes()
        {
            const auto* renderer = RE::BSGraphics::GetRendererData();
            const auto* creator = renderer ? reinterpret_cast<const std::byte*>(renderer->resourceCreator) : nullptr;
            const auto* allocator = creator ? Read<const std::byte*>(creator + ids::MeshMemory::kAllocator) : nullptr;
            if (!allocator) return;
            for (std::size_t i = 0; i < MeshPieces::kCount; ++i)
                g_pieces.See(i, Read<std::uint32_t>(allocator + i * ids::MeshMemory::kPieceSize + ids::MeshMemory::kUsed));
        }

        std::string Meshes()
        {
            std::string text = "mesh pieces of 128 MB, MB used (times seen empty again):";
            for (std::size_t i = 0; i < MeshPieces::kCount; ++i)
                text += std::format(" {:.1f} ({})", g_pieces.used[i] / 1048576.0, g_pieces.emptied[i]);
            return text;
        }

        std::string Files()
        {
            namespace cache = ids::StreamerCache;
            const auto* streamer = REL::Relocation<const std::byte*>{ cache::Streamer }.get();
            const auto first = Read<std::uintptr_t>(streamer + cache::kEntries);
            const auto next = Read<std::uintptr_t>(streamer + cache::kNextNew);
            const auto end = Read<std::uintptr_t>(streamer + cache::kEnd);
            if (!first) return "file cache: off";
            const auto pages = (next - first) / cache::kEntrySize;
            return std::format("file cache: {} of {} pages taken, {} MB; served from memory {}, read from disk {}", pages,
                (end - first) / cache::kEntrySize, pages / 16, Read<std::uint64_t>(streamer + cache::kServed), Read<std::uint64_t>(streamer + cache::kMissed));
        }

        void Tick()
        {
            static int second = 0;
            SeeMeshes();
            if (second++ % kSecondsPerLine == 0) Note("running");
        }
    }

    void Install()
    {
        // The game can get here again, after it has read all plugins anew.
        if (g_installed || !VerifiedRuntime("memory log")) return;
        g_installed = true;
        fusionframework::task::Every(std::chrono::seconds(1), SwitchedOn, Tick);
    }

    void Note(const char* a_moment)
    {
        if (!g_installed || !SwitchedOn()) return;
        spdlog::info("memory log ({}): {}; {}; {}", a_moment, pluginpages::Use(), Files(), Meshes());
    }
}
