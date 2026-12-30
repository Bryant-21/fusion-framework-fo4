#include "fusionframework/Game.h"
#include "CellSearch.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "CellSearchRules.h"
#include "FixSettings.h"
#include "PatchRuntime.h"

#include <atomic>
#include <chrono>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <utility>

// For each outdoor cell the game asks every plugin of the world for it. Only a master with a table of cell places answers at
// once; any other file is read from its start until the cell or the end of the world comes.
namespace fusionfixes::cellsearch {
    namespace {
        namespace ids = fusionframework::ids::CellSearch;
        using Clock = std::chrono::steady_clock;

        constexpr std::string_view kFeature = "cell search";
        constexpr std::uint64_t kCheckEvery = 64;
        constexpr std::uint64_t kLogEvery = 20000;
        constexpr std::int32_t kPersistentCell = 0x7FFFFFFF;  // what the game's search takes a world's persistent cell for

        std::array<std::uintptr_t, 1> g_original{};
        std::atomic_bool g_on{ false };
        std::atomic_bool g_broken{ false };

        // Loading threads and the main thread search at once, each with its own copy of the file. A table never changes, and
        // a search keeps the one it uses when all are forgotten.
        std::mutex g_lock;
        std::map<std::pair<const RE::TESWorldSpace*, const RE::TESFile*>, std::shared_ptr<const Blocks>> g_blocks;

        struct Totals {
            std::atomic_uint64_t searches{ 0 };
            std::atomic_uint64_t found{ 0 };
            std::atomic_int64_t time{ 0 };
            std::atomic_uint64_t checks{ 0 };
            std::atomic_int64_t ours{ 0 };
            std::atomic_int64_t games{ 0 };
        };
        Totals g_totals;
        std::atomic_uint64_t g_logged{ 0 };

        bool Original(RE::TESWorldSpace* a_world, RE::TESFile* a_file, std::int32_t a_x, std::int32_t a_y)
        {
            return reinterpret_cast<bool (*)(RE::TESWorldSpace*, RE::TESFile*, std::int32_t, std::int32_t)>(g_original[0])(a_world, a_file, a_x, a_y);
        }

        class Reader {
        public:
            explicit Reader(RE::TESFile& a_file) :
                _file(a_file) {}

            Entry Current() const
            {
                const auto& form = _file.currentform;
                return { form.form, form.length, form.flags, form.formID, _file.fileoffset };
            }

            void Next() { static_cast<void>(_file.NextForm(true)); }
            void PassGroup() { static_cast<void>(_file.NextGroup()); }
            bool Go(std::uint32_t a_offset) { return _file.SetOffset(a_offset) && _file.fileoffset == a_offset && _file.currentform.form == kGroup; }
            bool AtEnd() const { return _file.fileoffset >= _file.filesize; }

            bool IsCell(std::int32_t a_x, std::int32_t a_y)
            {
                if (_file.currentform.flags & kPersistent)
                    return false;
                std::array<std::int32_t, 3> place{};
                for (auto chunk = _file.GetTESChunk(); chunk; chunk = _file.GetTESChunk()) {
                    if (chunk == Name("XCLC")) {
                        static_cast<void>(_file.GetChunkData(place.data(), sizeof(place)));
                        break;
                    }
                    if (!_file.NextChunk())
                        break;
                }
                return place[0] == a_x && place[1] == a_y;
            }

        private:
            RE::TESFile& _file;
        };

        // A master's own table, which the game reads.
        bool HasCellPlaces(RE::TESWorldSpace* a_world, RE::TESFile* a_file)
        {
            using Fn = const RE::TESWorldSpace::OFFSET_DATA* (*)(RE::TESWorldSpace*, RE::TESFile*);
            static const auto offsets = REL::Relocation<Fn>{ ids::GetOffsetData };
            if (!a_file->flags.any(RE::TESFile::RecordFlag::kMaster))
                return false;
            const auto* data = offsets(a_world, a_file);
            return data && data->cellFileOffsets;
        }

        bool IsOpen(const RE::TESFile& a_file)
        {
            return a_file.hasGroups && a_file.file && *(reinterpret_cast<const bool*>(a_file.file) + ids::kFileOpen);
        }

        const RE::TESFile* Root(const RE::TESFile* a_file)
        {
            while (a_file->threadSafeParent)
                a_file = a_file->threadSafeParent;
            return a_file;
        }

        // Empty: the plugin does not have the world now, which the game answers with no. Null: it could not be read this time.
        std::optional<std::shared_ptr<const Blocks>> FindBlocks(RE::TESWorldSpace* a_world, RE::TESFile& a_file, Reader& a_reader)
        {
            const std::pair key{ static_cast<const RE::TESWorldSpace*>(a_world), Root(&a_file) };
            {
                const std::scoped_lock lock{ g_lock };
                if (const auto known = g_blocks.find(key); known != g_blocks.end())
                    return known->second;
            }
            static const auto findForm = REL::Relocation<bool (*)(RE::TESFile*, RE::TESForm*)>{ ids::FindForm };
            if (!findForm(&a_file, a_world))
                return std::nullopt;
            a_reader.Next();
            auto read = Blocks::Read(a_reader);
            if (!read)
                return std::shared_ptr<const Blocks>{};
            if (!read->Usable())
                spdlog::info("{}: {} has an unusual order of cells in {:08X}; the game searches it", kFeature, a_file.GetFilename(), a_world->GetFormID());
            const std::scoped_lock lock{ g_lock };
            return g_blocks.try_emplace(key, std::make_shared<const Blocks>(std::move(*read))).first->second;
        }

        bool Search(RE::TESWorldSpace* a_world, RE::TESFile* a_file, std::int32_t a_x, std::int32_t a_y)
        {
            if (!a_file || a_x == kPersistentCell || HasCellPlaces(a_world, a_file) || !IsOpen(*a_file))
                return Original(a_world, a_file, a_x, a_y);
            Reader reader{ *a_file };
            const auto blocks = FindBlocks(a_world, *a_file, reader);
            if (!blocks)
                return false;
            switch (*blocks ? (*blocks)->Find(reader, { a_x, a_y }) : Result::Unsure) {
            case Result::Found: {
                static const auto rewind = REL::Relocation<void (*)(RE::TESFile*)>{ ids::RewindChunk };
                rewind(a_file);
                return true;
            }
            case Result::Missing:
                // One caller ignores the answer and looks at the current record.
                a_file->currentform = {};
                return false;
            default:
                return Original(a_world, a_file, a_x, a_y);
            }
        }

        bool Check(RE::TESWorldSpace* a_world, RE::TESFile* a_file, std::int32_t a_x, std::int32_t a_y)
        {
            const auto start = Clock::now();
            const bool games = Original(a_world, a_file, a_x, a_y);
            const auto place = a_file ? a_file->fileoffset : 0;
            const auto middle = Clock::now();
            const bool ours = Search(a_world, a_file, a_x, a_y);
            const auto end = Clock::now();
            ++g_totals.checks;
            g_totals.games += (middle - start).count();
            g_totals.ours += (end - middle).count();
            if (games == ours && (!games || a_file->fileoffset == place))
                return ours;
            if (!g_broken.exchange(true))
                spdlog::error("{}: the table and the game disagree about {},{} of {:08X} in {}; the game's own search is back", kFeature, a_x, a_y,
                    a_world->GetFormID(), a_file->GetFilename());
            return Original(a_world, a_file, a_x, a_y);
        }

        void Log(bool a_on)
        {
            const auto searches = g_totals.searches.load();
            if (searches == g_logged.exchange(searches) || searches == 0)
                return;
            const auto ms = [](std::int64_t a_time) { return std::chrono::duration<double, std::milli>(Clock::duration{ a_time }).count(); };
            std::string both;
            if (const auto checks = g_totals.checks.load(); a_on && checks != 0)
                both = std::format("; {} searches made both ways: {:.1f} us with the table, {:.1f} us the game's way", checks,
                    ms(g_totals.ours) * 1000 / static_cast<double>(checks), ms(g_totals.games) * 1000 / static_cast<double>(checks));
            const std::scoped_lock lock{ g_lock };
            spdlog::info("{} ({}): {} searches in {:.1f} ms, {} cells found, {} tables{}", kFeature, a_on ? "with tables" : "the game's way", searches,
                ms(g_totals.time), g_totals.found.load(), g_blocks.size(), both);
        }

        // Any searching thread: one of them looks for changed settings, twice a second.
        void FollowSettings()
        {
            static std::atomic_uint64_t due{ 0 };
            const auto now = ::GetTickCount64();
            auto at = due.load(std::memory_order_relaxed);
            if (now < at || !due.compare_exchange_strong(at, now + 500))
                return;
            static std::atomic_uint64_t seen{ std::numeric_limits<std::uint64_t>::max() };
            const auto revision = fusionframework::config::Revision();
            if (seen.exchange(revision) == revision)
                return;
            const bool on = ReadSettings(*fusionframework::FrameworkToml().LoadShared()).cellSearch;
            if (g_on.exchange(on) == on)
                return;
            Log(!on);
            for (auto* total : { &g_totals.searches, &g_totals.found, &g_totals.checks })
                *total = 0;
            for (auto* total : { &g_totals.time, &g_totals.ours, &g_totals.games })
                *total = 0;
            spdlog::info("{}: {}", kFeature, on ? "with tables" : "the game's way");
        }

        bool FindCellInFile(RE::TESWorldSpace* a_world, RE::TESFile* a_file, std::int32_t a_x, std::int32_t a_y)
        {
            FollowSettings();
            const bool on = g_on && !g_broken;
            const auto count = ++g_totals.searches;
            const bool check = on && count % kCheckEvery == 0;
            const auto start = Clock::now();
            const bool found = (check ? &Check : on ? &Search : &Original)(a_world, a_file, a_x, a_y);
            if (!check)
                g_totals.time += (Clock::now() - start).count();
            if (found)
                ++g_totals.found;
            if (count % kLogEvery == 0)
                Log(on);
            return found;
        }

        constexpr std::array<std::uint8_t, 24> kEntry{ 0x40, 0x53, 0x55, 0x56, 0x57, 0x41, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xE9, 0x45, 0x8B,
            0xF8, 0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF1, 0x48 };
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature))
            return;
        const auto entry = REL::Relocation<std::uintptr_t>{ RE::ID::TESWorldSpace::FindCellInFile }.address();
        if (!VerifySite(kFeature, entry, kEntry))
            return;
        g_on = ReadSettings(*fusionframework::FrameworkToml().LoadShared()).cellSearch;
        if (Detour(kFeature, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&FindCellInFile) }, g_original))
            spdlog::info("{}: {}", kFeature, g_on ? "with tables" : "the game's way");
    }

    void Forget()
    {
        const std::scoped_lock lock{ g_lock };
        g_blocks.clear();
    }

    void LogTotals()
    {
        if (g_original[0])
            Log(g_on);
    }
}
