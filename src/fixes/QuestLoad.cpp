#include "fusionframework/Game.h"
#include "QuestLoad.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "PatchRuntime.h"
#include "QuestLoadRules.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <utility>

namespace fusionfixes::questload {
    namespace {
        namespace ids = fusionframework::ids::QuestLoad;
        using Lines = RE::BSScrapArray<RE::TESForm*>;
        static_assert(sizeof(Lines) == 0x20);
        static_assert(offsetof(RE::TESQuest, fileOffsets) == 0x58);
        static_assert(offsetof(RE::TESFile, threadSafeParent) == 0x8);

        constexpr std::string_view kPlaces = "known quest places";
        constexpr std::string_view kFeature = "quests of a save";

        using SetOffset_t = void (*)(RE::TESQuest*, RE::TESFile*, std::uint32_t);
        using LoadAll_t = void (*)();
        using LoadFromFile_t = void (*)(RE::TESQuest*, RE::TESFile*, Lines&);

        std::array<std::uintptr_t, 1> g_setOffset{};
        std::array<std::uintptr_t, 2> g_load{};
        std::atomic_uint32_t g_places{ 0 };

        auto FindPlace(RE::TESQuest& a_quest, const RE::TESFile* a_file)
        {
            return std::ranges::find(a_quest.fileOffsets, a_file, [](const auto& a_entry) { return a_entry.first; });
        }

        // The game files a quest's place in a plugin under the plugin's parent. The plugins it reads at the start have none, so
        // every place lands under "no plugin" and the next one overwrites it. The save load asks with the plugin itself.
        void SetOffsetForFile(RE::TESQuest* a_quest, RE::TESFile* a_file, std::uint32_t a_offset)
        {
            reinterpret_cast<SetOffset_t>(g_setOffset[0])(a_quest, a_file, a_offset);
            if (!a_file || !a_offset || a_file->threadSafeParent)
                return;
            if (const auto known = FindPlace(*a_quest, a_file); known != a_quest->fileOffsets.end()) {
                known->second = a_offset;
                return;
            }
            a_quest->fileOffsets.push_back({ a_file, a_offset });
            g_places.fetch_add(1, std::memory_order_relaxed);
        }

        // One save load; it runs on one thread and fills one list.
        struct Round {
            bool once = false;
            Lines* list = nullptr;
            std::unordered_set<RE::TESForm*> seen;
            std::uint32_t lines = 0;
            std::uint32_t records = 0;
            std::uint32_t atKnownPlace = 0;
        };
        thread_local Round* t_round = nullptr;

        void LoadAllChildDataFromFile(RE::TESQuest* a_quest, RE::TESFile* a_file, Lines& a_lines)
        {
            const auto original = reinterpret_cast<LoadFromFile_t>(g_load[1]);
            auto* round = t_round;
            if (round && !round->list)
                round->list = &a_lines;
            // A quest that starts by itself brings a short list of its own.
            if (!round || round->list != &a_lines)
                return original(a_quest, a_file, a_lines);
            const auto before = a_lines.size();
            if (round->once) {
                Lines fresh;
                original(a_quest, a_file, fresh);
                AppendNew(a_lines, fresh, round->seen);
            } else
                original(a_quest, a_file, a_lines);
            if (a_lines.size() == before)
                return;
            round->lines = a_lines.size();
            ++round->records;
            if (FindPlace(*a_quest, a_file) != a_quest->fileOffsets.end())
                ++round->atKnownPlace;
        }

        void LoadAllChildDataForAllQuests()
        {
            Round round{ .once = fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "bQuestLinesOnce", false) };
            auto* outer = std::exchange(t_round, &round);
            const auto start = std::chrono::steady_clock::now();
            reinterpret_cast<LoadAll_t>(g_load[0])();
            const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
            t_round = outer;
            if (round.records != 0)
                spdlog::info("{}: {} topics and scenes from {} quest records in {:.1f} ms; {} records at a known place, list searched {}", kFeature,
                    round.lines, round.records, took.count(), round.atKnownPlace, round.once ? "by table" : "from the start each time");
        }

        using Entry = std::array<std::uint8_t, 24>;
        constexpr Entry kSetOffsetOg{ 0x48, 0x85, 0xD2, 0x0F, 0x84, 0xA5, 0x00, 0x00, 0x00, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xF0, 0x48, 0x8B };
        constexpr Entry kSetOffsetAe{ 0x48, 0x85, 0xD2, 0x0F, 0x84, 0xA1, 0x00, 0x00, 0x00, 0x48, 0x89, 0x74, 0x24, 0x10, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x41, 0x8B, 0xF8, 0x48, 0x8B };
        // The order of g_load.
        constexpr std::array<Entry, 2> kLoadOg{ {
            { 0x48, 0x8B, 0xC4, 0x55, 0x48, 0x8D, 0x68, 0xA1, 0x48, 0x81, 0xEC, 0xA0, 0x00, 0x00, 0x00, 0x48, 0x89, 0x58, 0x20, 0x48, 0x89, 0x78, 0xE8, 0x4C },
            { 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x48, 0x8B, 0xF1, 0x48, 0x8B, 0x49, 0x08, 0x49, 0x8B },
        } };
        constexpr std::array<Entry, 2> kLoadAe{ {
            { 0x40, 0x55, 0x53, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0xE1, 0x48, 0x81, 0xEC, 0x98, 0x00, 0x00 },
            { 0x48, 0x89, 0x6C, 0x24, 0x18, 0x48, 0x89, 0x74, 0x24, 0x20, 0x57, 0x48, 0x83, 0xEC, 0x40, 0x48, 0x8B, 0xF1, 0x49, 0x8B, 0xE8, 0x48, 0x8B, 0x49 },
        } };
    }

    void InstallPlaces()
    {
        const auto og = VerifiedRuntime(kPlaces);
        if (!og)
            return;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::SetOffsetForFile }.address() };
        if (VerifySite(kPlaces, targets[0], *og ? kSetOffsetOg : kSetOffsetAe) &&
            Detour(kPlaces, targets, std::array{ reinterpret_cast<std::uintptr_t>(&SetOffsetForFile) }, g_setOffset))
            spdlog::info("{}: kept for every plugin", kPlaces);
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        const std::array targets{ REL::Relocation<std::uintptr_t>{ ids::LoadAllChildDataForAllQuests }.address(),
            REL::Relocation<std::uintptr_t>{ ids::LoadAllChildDataFromFile }.address() };
        const auto& entries = *og ? kLoadOg : kLoadAe;
        for (std::size_t i = 0; i < targets.size(); ++i)
            if (!VerifySite(kFeature, targets[i], entries[i]))
                return;
        if (Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&LoadAllChildDataForAllQuests),
                reinterpret_cast<std::uintptr_t>(&LoadAllChildDataFromFile) }, g_load))
            spdlog::info("{}: watched, {} places of quest records kept", kFeature, g_places.load());
    }
}
