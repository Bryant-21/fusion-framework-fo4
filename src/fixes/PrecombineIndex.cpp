#include "fusionframework/Game.h"
#include "fusionframework/Hooks.h"

#include "PrecombineIndex.h"
#include "PrecombineIndexCore.h"
#include "../GameIDs.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <vector>

namespace fusionfixes::precombineindex {
    namespace {
        // BGSCombinedCellGeometryDB::CDX, the same on OG and AE.
        constexpr std::size_t kCdxSize = 0x38;
        constexpr std::size_t kLockOffset = 0x0C;  // BSReadWriteLock
        constexpr std::size_t kLockSize = 8;
        constexpr std::size_t kPagerOffset = 0x14;
        constexpr std::size_t kTreeOffset = 0x18;

        struct TreeFields {
            void* pager;
            void* root;
            void* rootHandle;  // the page pointer itself for CDX::Pager
            std::uint32_t count;
            std::uint32_t height;
        };
        static_assert(sizeof(TreeFields) == kCdxSize - kTreeOffset);

        // A copy of the engine's CDX that owns another tree. Every reader behind BatchRequest
        // and PreloadGrid reaches the tree and its lock through `this`; none uses the pager.
        struct Shadow {
            alignas(8) std::array<std::byte, kCdxSize> cdx{};
            Tree tree;
            std::string stem;
            // Set when the plugin's whole `<plugin>.cdx` is here, not only its exterior side file.
            bool interiors = false;
            std::atomic_flag routedBatch, routedGrid, routedGoto;
        };

        TreeFields& FieldsOf(std::byte* cdx) { return *reinterpret_cast<TreeFields*>(cdx + kTreeOffset); }

        std::array<std::atomic<Shadow*>, 256> shadows{};
        std::atomic<std::byte*> engineCdx{};
        // [Precombines] bOverflowIndex: other plugins' CDX may move out of the engine's tree.
        bool overflowIndex = false;

        Shadow* ShadowFor(std::uint64_t key)
        {
            auto* shadow = shadows[PluginByte(key)].load(std::memory_order_acquire);
            return shadow && (shadow->interiors || IsExterior(key)) ? shadow : nullptr;
        }

        std::uint32_t RootChildren(std::byte* cdx)
        {
            const auto* root = static_cast<const std::byte*>(FieldsOf(cdx).root);
            if (!root) return 0;
            std::uint32_t count = 0;
            std::memcpy(&count, root + kCountOffset, sizeof(count));
            return count & kLeafFlag ? 1 : count + 1;
        }

        void NoteFirst(std::atomic_flag& flag, const Shadow& shadow, const char* entry, std::uint64_t key)
        {
            if (!flag.test_and_set(std::memory_order_relaxed))
                spdlog::info("precombine index: first {} routed to {}'s index (key {:016X})", entry, shadow.stem, key);
        }

        using RegisterFn = void (*)(std::byte*, const char*, std::uint64_t);
        using BatchRequestFn = bool (*)(std::byte*, const Row*, std::uint32_t, void*);
        using PreloadGridFn = void (*)(std::byte*, std::uint32_t, std::int32_t, std::int32_t, void*, std::uint32_t);
        using CursorGotoFn = bool (*)(TreeFields*, void*, const Row*);
        RegisterFn originalRegister{};
        BatchRequestFn originalBatchRequest{};
        PreloadGridFn originalPreloadGrid{};
        CursorGotoFn originalCursorGoto{};

        // Register rewrites one CELL byte with `index`: 0 is Fallout4.esm's and light plugins
        // can't use it, so neither can have a second index.
        bool CanShadow(const char* name, std::uint64_t index) { return name && index != 0 && index < 0xFE; }

        // Returns the plugin's own rows when its `<plugin>.cdx` would overflow the engine's tree,
        // which then never sees the file. A CDX the game reads from an archive stays with the engine.
        std::optional<std::vector<Row>> TakeOver(std::byte* cdx, const char* name, std::uint64_t index)
        {
            if (!overflowIndex || !CanShadow(name, index)) return std::nullopt;
            const auto path = std::filesystem::path("Data") / std::filesystem::path(name).filename();
            std::error_code missing;
            const auto bytes = std::filesystem::file_size(path, missing);
            if (missing || bytes < 8) return std::nullopt;
            const auto incoming = (bytes - 8) / sizeof(Row);
            const auto& tree = FieldsOf(cdx);
            const auto headroom = EngineHeadroom(tree.count, tree.height, RootChildren(cdx));
            if (incoming <= headroom) return std::nullopt;

            std::string error;
            auto rows = ReadRows(path, error);
            if (rows.empty()) {
                spdlog::error("precombine index: {} would overflow the engine index but could not be read{}{}",
                    path.string(), error.empty() ? "" : ": ", error);
                return std::nullopt;
            }
            const auto fallout4Rows = std::ranges::count_if(rows, [](const Row& row) { return PluginByte(row.key) == 0; });
            spdlog::warn("precombine index: {} has {} rows and the engine index ({} rows, root {}/{}) has room for about {}; "
                         "its CELLs use a separate index",
                path.filename().string(), rows.size(), tree.count, RootChildren(cdx), kInnerKeys + 1, headroom);
            if (fallout4Rows)
                spdlog::warn("precombine index: {} rows of {} are for Fallout4.esm CELLs and are dropped",
                    fallout4Rows, path.filename().string());
            return PluginOwnRows(std::move(rows), static_cast<std::uint8_t>(index));
        }

        void LoadShadow(std::byte* cdx, const char* name, std::uint64_t index, std::vector<Row> rows, bool interiors)
        {
            if (!CanShadow(name, index)) return;
            const auto plugin = static_cast<std::uint8_t>(index);
            const auto stem = std::filesystem::path(name).stem().string();
            const auto path = std::filesystem::path("Data") / (stem + " - Exterior.cdx");
            // A different stem here got the slot by its SCellResourceIndexFileList position; it is replaced below.
            if (auto* current = shadows[plugin].load(); current && _stricmp(current->stem.c_str(), stem.c_str()) == 0) return;

            const auto started = std::chrono::steady_clock::now();
            std::string error;
            std::error_code ignored;
            if (std::filesystem::is_regular_file(path, ignored)) {
                auto exterior = ReadRows(path, error);
                std::erase_if(exterior, [](const Row& row) { return !IsExterior(row.key); });
                exterior = PluginOwnRows(std::move(exterior), plugin);
                if (exterior.empty())
                    spdlog::error("precombine index: {} has no exterior rows{}{}", path.string(), error.empty() ? "" : ": ", error);
                const auto merged = rows.size();
                rows.insert(rows.end(), exterior.begin(), exterior.end());
                std::ranges::inplace_merge(rows, rows.begin() + merged);
                rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
            }
            if (rows.empty()) return;

            const auto engineHeight = FieldsOf(cdx).height;
            const auto height = std::max(engineHeight, LevelsFor(rows.size()));
            auto shadow = std::make_unique<Shadow>();
            shadow->tree = Tree::Build(rows, height, error);
            if (!shadow->tree.Root()) {
                spdlog::error("precombine index: {} not loaded: {}", stem, error);
                return;
            }
            std::memcpy(shadow->cdx.data(), cdx, kCdxSize);
            std::memset(shadow->cdx.data() + kLockOffset, 0, kLockSize);
            FieldsOf(shadow->cdx.data()) = { shadow->cdx.data() + kPagerOffset, shadow->tree.Root(),
                                             shadow->tree.Root(), shadow->tree.Count(), height };
            shadow->stem = stem;
            shadow->interiors = interiors;

            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started);
            spdlog::info("precombine index: {} {} rows of {} in a {}-level tree ({} MB, {} ms), plugin index {:02X}",
                shadow->tree.Count(), interiors ? "interior and exterior" : "exterior", stem, height,
                shadow->tree.Bytes() >> 20, ms.count(), plugin);
            if (height != engineHeight)
                spdlog::warn("precombine index: engine index is {} levels, so RequestPreload keeps it for these CELLs", engineHeight);

            // A CDX named in the INI's SCellResourceIndexFileList is registered first by its list
            // position, then again by its plugin's load index, so the later registration wins.
            for (std::size_t earlier = 0; earlier < shadows.size(); ++earlier) {
                auto* old = shadows[earlier].load(std::memory_order_acquire);
                if (!old || _stricmp(old->stem.c_str(), stem.c_str()) != 0) continue;
                shadows[earlier].store(nullptr, std::memory_order_release);
                delete old;
                spdlog::warn("precombine index: {}.cdx was registered at index {:02X} and again at {:02X}; keeping {:02X}. "
                             "Remove it from SCellResourceIndexFileList: the engine loads its rows twice",
                    stem, earlier, plugin, plugin);
            }
            // Lives as long as the engine's own index, which is never torn down before exit.
            delete shadows[plugin].exchange(shadow.release(), std::memory_order_acq_rel);
        }

        void Register(std::byte* cdx, const char* name, std::uint64_t index)
        {
            std::optional<std::vector<Row>> takenOver;
            try {
                takenOver = TakeOver(cdx, name, index);
            } catch (const std::exception& e) {
                spdlog::error("precombine index: sizing {} failed, leaving it to the engine: {}", name ? name : "?", e.what());
            }
            if (!takenOver) {
                originalRegister(cdx, name, index);
                spdlog::info("precombine index: engine registered {} at {:02X}; {} rows, root {}/{}", name ? name : "?",
                    index, FieldsOf(cdx).count, RootChildren(cdx), kInnerKeys + 1);
            }
            engineCdx.store(cdx, std::memory_order_release);
            try {
                LoadShadow(cdx, name, index, takenOver ? std::move(*takenOver) : std::vector<Row>{}, takenOver.has_value());
            } catch (const std::exception& e) {
                spdlog::error("precombine index: separate index for {} not loaded: {}", name ? name : "?", e.what());
            }
        }

        bool BatchRequest(std::byte* cdx, const Row* key, std::uint32_t priority, void* task)
        {
            if (auto* shadow = key ? ShadowFor(key->key) : nullptr) {
                NoteFirst(shadow->routedBatch, *shadow, "BatchRequest", key->key);
                cdx = shadow->cdx.data();
            }
            return originalBatchRequest(cdx, key, priority, task);
        }

        // Its keys are `world << 32 | grid`, marked interior (0x80) only without a worldspace.
        void PreloadGrid(std::byte* cdx, std::uint32_t world, std::int32_t x, std::int32_t y, void* worldSpace,
            std::uint32_t priority)
        {
            if (auto* shadow = worldSpace ? shadows[world >> 24].load(std::memory_order_acquire) : nullptr) {
                NoteFirst(shadow->routedGrid, *shadow, "PreloadGrid", std::uint64_t{ world } << 32);
                cdx = shadow->cdx.data();
            }
            originalPreloadGrid(cdx, world, x, y, worldSpace, priority);
        }

        // RequestPreload looks up the engine's own index, then compares the cursor depth with that
        // tree's height before reading the row, so only a shadow of the same height can stand in.
        bool CursorGoto(TreeFields* tree, void* cursor, const Row* key)
        {
            auto* engine = engineCdx.load(std::memory_order_acquire);
            if (engine && key && tree == &FieldsOf(engine)) {
                if (auto* shadow = ShadowFor(key->key); shadow && FieldsOf(shadow->cdx.data()).height == tree->height) {
                    NoteFirst(shadow->routedGoto, *shadow, "CursorGoto", key->key);
                    tree = &FieldsOf(shadow->cdx.data());
                }
            }
            return originalCursorGoto(tree, cursor, key);
        }
    }

    void Install(bool overflowIndexEnabled)
    {
        overflowIndex = overflowIndexEnabled;
        using fusionframework::hooks::Hook;
        const std::array<Hook, 4> hooks{{
            { fusionframework::ids::PrecombineIndex::Register, reinterpret_cast<void*>(&Register), reinterpret_cast<void**>(&originalRegister) },
            { fusionframework::ids::PrecombineIndex::BatchRequest, reinterpret_cast<void*>(&BatchRequest),
                reinterpret_cast<void**>(&originalBatchRequest) },
            { fusionframework::ids::PrecombineIndex::PreloadGrid, reinterpret_cast<void*>(&PreloadGrid),
                reinterpret_cast<void**>(&originalPreloadGrid) },
            { fusionframework::ids::PrecombineIndex::CursorGoto, reinterpret_cast<void*>(&CursorGoto),
                reinterpret_cast<void**>(&originalCursorGoto) },
        }};
        if (fusionframework::hooks::Install(hooks, "precombine index unavailable"))
            spdlog::info("precombine index: CDX hooks installed (overflow index {})", overflowIndex ? "on" : "off");
    }
}
