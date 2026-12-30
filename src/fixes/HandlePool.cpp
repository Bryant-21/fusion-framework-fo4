#include "HandlePool.h"
#include "HandlePoolRules.h"
#include "FixSettings.h"
#include "GameLimits.h"
#include "PatchRuntime.h"
#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "fusionframework/Task.h"
#include "kit/Localization.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <unordered_map>

namespace fusionfixes::handlepool {
    namespace {
        using namespace std::chrono_literals;
        using fusionframework::ids::HandlePool::Lock;
        using fusionframework::ids::HandlePool::Table;

        // A leak can add a reference to the player in every frame, so he is looked at more often than the table.
        constexpr auto kPlayerInterval = 2s;
        constexpr auto kPoolInterval = 3min;
        constexpr std::uint32_t kSlice = 1024;
        constexpr std::uint32_t kPersistent = 0x400;

        bool g_og = false;
        std::atomic_bool g_loaded{ false };
        std::atomic_bool g_layoutChanged{ false };
        std::atomic<std::uint32_t> g_used{ 0 };
        std::atomic<std::uint32_t> g_playerReferences{ 0 };
        std::atomic_bool g_showPool{ false };
        std::atomic_bool g_showPlayer{ false };
        bool g_usable = false;
        std::mutex g_nearLock;
        std::vector<limits::Row> g_near;

        // On 1.10.984 and later the game allocates the table, and frees it as it closes: read the pointer again for each slice.
        const Entry* Entries()
        {
            const auto address = Table.address();
            return g_og ? reinterpret_cast<const Entry*>(address) : std::atomic_ref(*reinterpret_cast<const Entry**>(address)).load();
        }

        template <class F>
        bool EachSlice(F a_visit)
        {
            for (std::uint32_t first = 0; first < kPoolSize; first += kSlice) {
                const auto* entries = Entries();
                if (!entries)
                    return false;
                a_visit(std::span(entries + first, kSlice));
            }
            return true;
        }

        // Without the engine's lock: a handle made or freed meanwhile only moves the count by one.
        std::optional<std::uint32_t> Count()
        {
            std::uint32_t used = 0;
            if (!EachSlice([&](auto a_slice) { used += CountInUse(a_slice); }))
                return std::nullopt;
            return used;
        }

        const RE::TESFile* Keeper(const RE::TESForm& a_reference)
        {
            const auto* files = a_reference.sourceFiles.array;
            if (!files || files->empty())
                return nullptr;
            // The game never unloads an object that a plugin without the master flag places or changes, whichever plugin it came from.
            for (const auto* file : *files)
                if (file && !file->flags.all(RE::TESFile::RecordFlag::kMaster))
                    return file;
            return (*files)[0];
        }

        // An entry's object can go away at any moment without the lock, so this holds it, for one small slice at a time.
        void LogKeepers()
        {
            std::unordered_map<const RE::TESFile*, std::uint32_t> kept;
            std::uint32_t permanent = 0, made = 0;
            auto& lock = *reinterpret_cast<RE::BSReadWriteLock*>(Lock.address());
            for (std::uint32_t first = 0; first < kPoolSize; first += kSlice) {
                RE::BSAutoReadLock guard{ lock };
                const auto* entries = Entries();
                if (!entries)
                    return;
                for (const auto& entry : std::span(entries + first, kSlice)) {
                    if (!(entry.bits & kInUse) || !entry.object)
                        continue;
                    const auto& reference = *static_cast<const RE::TESObjectREFR*>(reinterpret_cast<const RE::BSHandleRefObject*>(entry.object));
                    if (reference.formID >= 0xFF000000)
                        ++made;
                    else if (reference.formFlags & kPersistent) {
                        ++permanent;
                        if (const auto* file = Keeper(reference))
                            ++kept[file];
                    }
                }
            }
            std::vector<PluginUse> plugins;
            for (const auto& [file, objects] : kept)
                plugins.push_back({ std::string(file->GetFilename()), file->flags.all(RE::TESFile::RecordFlag::kMaster), objects });
            spdlog::info("reference handles: {} placed objects stay in memory for the whole session, {} objects were made while playing. The plugins that keep the most:",
                permanent, made);
            for (const auto& plugin : Largest(std::move(plugins)))
                spdlog::info("    {:>8}  {}{}", plugin.objects, plugin.name,
                    plugin.master ? "" : "  (no master flag: the game keeps every object it places or changes)");
        }

        void CheckPlayer()
        {
            static WarnOnce line;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player)
                return;
            const auto references = player->QRefCount();
            g_playerReferences = references;
            if (!line.Check(references, kPlayerCountWarn, kPlayerCountWarn / 2))
                return;
            spdlog::warn("the player is held by {} references and the game can count only {}: a mod's DLL takes them and does not give them back. "
                         "At the limit the game loses the player and crashes. Save, then restart the game.", references, kCountMask);
            g_showPlayer = true;
        }

        // The other tables of the game. One line for each load.
        void CheckTables(bool a_afterLoad, bool a_pluginMessage)
        {
            static limits::Warned warned;
            const auto rows = limits::Read();
            if (a_afterLoad)
                spdlog::info("limits: {}{}", limits::Describe(rows),
                    g_usable ? std::format("; reference handles: {} of {}; references to the player: {} of {}", g_used.load(), kPoolSize, g_playerReferences.load(), kCountMask) : "");
            for (const auto& row : rows) {
                // The main menu has already named the plugins past the limit.
                const bool told = a_pluginMessage && row.table == limits::Table::kFullPlugins && row.used > row.limit;
                if (told || !warned.First(row))
                    continue;
                spdlog::warn("limits: nearly full, {}", limits::Describe({ row }));
                const std::scoped_lock lock{ g_nearLock };
                g_near.push_back(row);
            }
        }

        void CheckPool(bool a_afterLoad, int a_warnPercent)
        {
            static WarnOnce line;
            static bool named = false;
            const auto used = Count();
            if (!used)
                return;
            g_used = *used;
            if (a_afterLoad)
                line = {};
            const auto percent = Percent(*used);
            const bool warn = line.Check(percent, a_warnPercent, a_warnPercent - 5);
            spdlog::log(warn ? spdlog::level::warn : spdlog::level::info,
                "reference handles: {} of {} in use ({}%); references to the player: {} of {}", *used, kPoolSize, percent, g_playerReferences.load(), kCountMask);
            if (warn || !named)
                LogKeepers();
            named = true;
            if (warn)
                g_showPool = true;
        }

        // On the ticker's thread; true when there is something to show.
        bool Watch()
        {
            static auto next = std::chrono::steady_clock::now();
            const auto toml = fusionframework::FrameworkToml().LoadShared();
            const auto settings = ReadSettings(*toml);
            if (!settings.handleWatch)
                return false;
            const auto now = std::chrono::steady_clock::now();
            const bool afterLoad = g_loaded.exchange(false);
            if (g_usable) {
                CheckPlayer();
                if (afterLoad || now >= next) {
                    next = now + kPoolInterval;
                    CheckPool(afterLoad, settings.handleWarnPercent);
                }
            }
            CheckTables(afterLoad, settings.pluginLimit);
            const std::scoped_lock lock{ g_nearLock };
            return g_showPool || g_showPlayer || !g_near.empty();
        }

        void Show()
        {
            using fusionui::localization::Format;
            if (g_showPool.exchange(false)) {
                const auto used = g_used.load();
                RE::SendHUDMessage::ShowHUDMessage(
                    Format("Fusion: {}% of the game's reference handles are in use. When they run out, objects go missing and the game crashes. FusionFramework.log names the mods that use the most.",
                        Percent(used)).c_str(), nullptr, false, true);
            }
            if (g_showPlayer.exchange(false))
                RE::SendHUDMessage::ShowHUDMessage(
                    fusionui::localization::Text("Fusion: a mod keeps too many references to the player, and the game will crash. Save, then restart the game.").c_str(),
                    nullptr, false, true);
            std::vector<limits::Row> full;
            {
                const std::scoped_lock lock{ g_nearLock };
                full.swap(g_near);
            }
            for (const auto& row : full)
                RE::SendHUDMessage::ShowHUDMessage(
                    Format("Fusion: one of the game's limits is nearly reached. {}: {} of {}. Past it things go missing or the game crashes.", limits::Name(row.table), row.used, row.limit).c_str(),
                    nullptr, false, true);
        }

        // Settles the packing for the session: nothing changes it once the table is in use.
        bool Usable()
        {
            const auto og = VerifiedRuntime("reference handle watch");
            if (!og)
                return false;
            g_og = *og;
            const auto* player = RE::PlayerCharacter::GetSingleton();
            const auto* object = static_cast<const RE::BSHandleRefObject*>(player);
            if (player && OwnLayout(Entries(), object->refCount, reinterpret_cast<const std::uint8_t*>(object)))
                return true;
            g_layoutChanged = true;
            spdlog::info("reference handles: not counted, the game's handles are packed another way{}",
                ::GetModuleHandleW(L"Addictol.dll") ? " (Addictol's bRefExtended). Addictol has its own warning. With it one object can be held only 255 times" : "");
            return false;
        }
    }

    void OnGameLoaded()
    {
        static std::once_flag started;
        std::call_once(started, [] {
            g_usable = Usable();
            fusionframework::task::Every(kPlayerInterval, Watch, Show);
        });
        g_loaded = true;
    }

    std::uint32_t Used()
    {
        return g_used;
    }

    std::uint32_t PlayerReferences()
    {
        return g_playerReferences;
    }

    bool LayoutChanged()
    {
        return g_layoutChanged;
    }
}
