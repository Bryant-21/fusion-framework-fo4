#include "fusionframework/Game.h"
#include "RecordParts.h"

#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "RecordPartsRules.h"

#include <chrono>

// To give a record its defaults, link it, copy it or clear it, the game first lists its parts (name, model, value, ...). It asks
// the record's class for 34 of them by comparing class names, for every record again.
namespace fusionfixes::recordparts {
    namespace {
        namespace ids = fusionframework::ids::RecordParts;
        using Clock = std::chrono::steady_clock;

        constexpr std::string_view kFeature = "record parts";
        constexpr std::uint32_t kCheckEvery = 1024;

        std::array<std::uintptr_t, 1> g_original{};
        std::uintptr_t g_part = 0;
        Classes<> g_classes;
        std::atomic_bool g_broken{ false };
        std::atomic_uint64_t g_answered{ 0 };
        std::atomic_uint64_t g_checks{ 0 };
        std::atomic_int64_t g_ours{ 0 };
        std::atomic_int64_t g_games{ 0 };

        void Original(Parts& a_out, const std::byte* a_record) { reinterpret_cast<void (*)(Parts&, const std::byte*)>(g_original[0])(a_out, a_record); }

        consteval std::uint32_t Tag(const char (&a_text)[5])
        {
            return static_cast<std::uint32_t>(a_text[0]) | static_cast<std::uint32_t>(a_text[1]) << 8 | static_cast<std::uint32_t>(a_text[2]) << 16 |
                   static_cast<std::uint32_t>(a_text[3]) << 24;
        }

        // The game's questions to the record, in its order.
        void AskRecord(Parts& a_out, const std::byte* a_record, const Class& a_class)
        {
            const auto ask = [&](std::uint32_t a_tag) { return reinterpret_cast<const std::byte* (*)(const std::byte*, std::uint32_t)>(g_part)(a_record, a_tag); };
            const auto askClass = [&](std::size_t a_function) {
                return reinterpret_cast<const std::byte* (*)(const std::byte*)>((*reinterpret_cast<const std::uintptr_t* const*>(a_record))[a_function])(a_record);
            };
            a_out[41] = ask(Tag("CFLR"));
            a_out[5] = ask(Tag("CCNT"));
            a_out[35] = ask(Tag("APPA"));
            if (!(a_out[36] = ask(Tag("OBJT"))))
                a_out[36] = askClass(0x44);
            if (!(a_out[37] = ask(Tag("PTRN"))))
                a_out[37] = askClass(0x45);
            a_out[38] = ask(Tag("CMFI"));
            if (!(a_out[kPropertySheet] = ask(Tag("CPRS"))))
                a_out[kPropertySheet] = a_class.PropertySheet(a_record);
            a_out[42] = ask(Tag("CNTR"));
            a_out[43] = ask(Tag("CCUS"));
            if (!(a_out[44] = ask(Tag("CATC"))))
                a_out[44] = askClass(0x46);
            a_out[45] = ask(Tag("FEIM"));
        }

        void Answer(Parts& a_out, const std::byte* a_record, const Class& a_class)
        {
            a_class.Place(a_record, a_out);
            AskRecord(a_out, a_record, a_class);
        }

        void Check(Parts& a_out, const std::byte* a_record, const Class& a_class)
        {
            Parts ours;
            const auto start = Clock::now();
            Answer(ours, a_record, a_class);
            const auto middle = Clock::now();
            Original(a_out, a_record);
            const auto end = Clock::now();
            g_ours += (middle - start).count();
            g_games += (end - middle).count();
            ++g_checks;
            if (ours != a_out && !g_broken.exchange(true))
                spdlog::error("{}: the table and the game disagree for record {:08X}; the game's own search is back", kFeature,
                    reinterpret_cast<const RE::TESForm*>(a_record)->GetFormID());
        }

        // Many threads at once, at the start and while places load.
        void InitFormComponentArray(Parts& a_out, const std::byte* a_record)
        {
            if (g_broken.load(std::memory_order_relaxed))
                return Original(a_out, a_record);
            const auto id = *reinterpret_cast<const std::uintptr_t*>(a_record);
            const auto* known = g_classes.Find(id);
            if (!known) {
                Original(a_out, a_record);
                const auto* form = reinterpret_cast<const RE::TESForm*>(a_record);
                g_classes.Add(Learn(id, a_record, a_out, reinterpret_cast<const std::byte*>(RE::fallout_cast<const RE::BGSPropertySheet*>(form))));
                return;
            }
            thread_local std::uint32_t turn = 0;
            if (++turn % kCheckEvery == 0) {
                g_answered.fetch_add(kCheckEvery, std::memory_order_relaxed);
                return Check(a_out, a_record, *known);
            }
            Answer(a_out, a_record, *known);
        }

        constexpr std::array<std::uint8_t, 24> kEntryOg{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30,
            0x48, 0x8B, 0xDA, 0x41, 0xB8, 0x70, 0x01, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 24> kEntryAe{ 0x48, 0x89, 0x5C, 0x24, 0x08, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30,
            0x48, 0x8B, 0xDA, 0x48, 0x8B, 0xF9, 0x48, 0x83, 0xC1 };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const auto entry = REL::Relocation<std::uintptr_t>{ ids::InitFormComponentArray }.address();
        if (!VerifySite(kFeature, entry, *og ? kEntryOg : kEntryAe))
            return;
        g_part = REL::Relocation<std::uintptr_t>{ ids::GetFormComponent }.address();
        if (Detour(kFeature, std::array{ entry }, std::array{ reinterpret_cast<std::uintptr_t>(&InitFormComponentArray) }, g_original))
            spdlog::info("{}: looked up once for each class of record", kFeature);
    }

    void LogTotals()
    {
        const auto checks = g_checks.load();
        if (checks == 0)
            return;
        const auto each = [&](std::int64_t a_time) { return std::chrono::duration<double, std::micro>(Clock::duration{ a_time }).count() / static_cast<double>(checks); };
        const auto ours = each(g_ours), games = each(g_games);
        const auto answered = g_answered.load();
        spdlog::info("{}: about {} records of {} classes; {} timed both ways: {:.2f} us with the table, {:.2f} us the game's way = about {:.2f} s less work, "
                     "spread over all threads",
            kFeature, answered, g_classes.Size(), checks, ours, games, (games - ours) * static_cast<double>(answered) / 1e6);
    }
}
