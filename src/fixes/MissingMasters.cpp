#include "fusionframework/Game.h"

#include "MissingMasters.h"
#include "MissingMastersRules.h"
#include "PatchRuntime.h"
#include "ScaleformFirstInit.h"
#include "../GameIDs.h"
#include "kit/Localization.h"

#include <REL/Trampoline.h>

#include <algorithm>
#include <set>
#include <utility>

// docs/fixes/missing-masters.md
namespace fusionfixes::missingmasters {
    namespace {
        namespace ids = fusionframework::ids::MissingMasters;
        using Flag = RE::TESFile::RecordFlag;

        struct Missing {
            std::string plugin;
            std::string needs;
        };

        REL::Trampoline g_trampoline{ "FusionFixes_MissingMasters" };
        std::vector<Missing> g_leftOut;
        bool g_unshown = false;

        bool IsLeftOut(const RE::TESFile* a_file)
        {
            return std::ranges::any_of(g_leftOut, [&](const auto& a_missing) { return a_missing.plugin == a_file->filename; });
        }

        // The game does not check a plugin whose own master is missing, and says nothing. But at the first plugin that needs that
        // one it loads no plugin at all and then crashes on the player's race. So Plugins.txt tells what the player switched on.
        void LeaveOut(RE::TESDataHandler& a_data)
        {
            static const REL::Relocation<void (*)(RE::BSTArray<RE::BSFixedString>&, bool)> collectFiles{ ids::CollectFiles };
            RE::BSTArray<RE::BSFixedString> lines;
            collectFiles(lines, true);
            std::set<const char*, NameLess> switchedOn;
            for (const auto& line : lines)
                switchedOn.insert(line.c_str());

            std::vector<RE::TESFile*> files;
            std::vector<Plugin> plugins;
            for (auto* file : a_data.files) {
                if (!file)
                    break;
                const bool listed = switchedOn.contains(file->filename);
                // Left out earlier in this session; its master may be there now.
                if (listed && IsLeftOut(file))
                    file->flags.set(Flag::kChecked);
                auto& plugin = plugins.emplace_back(file->filename, listed || file->flags.all(Flag::kChecked), file->fileHeaderInfo.version);
                files.push_back(file);
                for (const auto* master : file->masters) {
                    if (!master)
                        break;
                    plugin.masters.push_back(master);
                }
            }
            g_leftOut.clear();
            for (const auto& [index, needs] : FindLeftOut(plugins)) {
                files[index]->flags.reset(Flag::kChecked);
                g_leftOut.push_back({ files[index]->filename, needs });
                spdlog::error("missing masters: {} is left out, it needs {}, which is missing, left out or too new for this game", files[index]->filename, needs);
            }
            g_unshown = !g_leftOut.empty();
            spdlog::info("missing masters: {} plugins checked, {} left out", plugins.size(), g_leftOut.size());
        }

        using CompileFilesFn = bool (*)(RE::TESDataHandler*, bool);
        CompileFilesFn g_compileFiles = nullptr;

        bool CompileFiles(RE::TESDataHandler* a_data, bool a_downloadedOnly)
        {
            LeaveOut(*a_data);
            return g_compileFiles(a_data, a_downloadedOnly);
        }

        // The game writes Plugins.txt when the player changes the list in its own menu, and would then save the plugins left out
        // here as switched off. With none switched on, the player has just turned off all of them.
        using WriteOutFn = bool (*)(const RE::BSTArray<RE::TESFile*>*);
        WriteOutFn g_writeOut = nullptr;

        bool WriteOut(const RE::BSTArray<RE::TESFile*>* a_files)
        {
            const auto checked = [](const RE::TESFile* a_file) { return a_file && a_file->flags.all(Flag::kChecked); };
            std::vector<RE::TESFile*> kept;
            if (std::ranges::none_of(*a_files, checked))
                g_leftOut.clear();
            for (auto* file : *a_files) {
                if (!file || !IsLeftOut(file))
                    continue;
                if (checked(file))  // The player switched it on in the menu and may switch it off again.
                    std::erase_if(g_leftOut, [&](const auto& a_missing) { return a_missing.plugin == file->filename; });
                else
                    kept.push_back(file);
            }
            for (auto* file : kept)
                file->flags.set(Flag::kChecked);
            const auto written = g_writeOut(a_files);
            for (auto* file : kept)
                file->flags.reset(Flag::kChecked);
            return written;
        }

        // An NPC whose race comes from a mod that is missing or too old. This function and some 90 others read the race without a
        // test, so the crash is certain and the NPC gets a race instead of each of them a guard. Only in memory.
        using InitItemFn = void (*)(RE::Actor*);
        InitItemFn g_initItem = nullptr;

        void InitItem(RE::Actor* a_actor)
        {
            constexpr RE::TESFormID kHumanRace = 0x00013746;
            auto* base = a_actor->data.objectReference;
            if (auto* npc = base ? base->As<RE::TESNPC>() : nullptr; npc && !npc->formRace) {
                if (auto* human = RE::TESForm::GetFormByID<RE::TESRace>(kHumanRace)) {
                    npc->formRace = human;
                    const auto* file = npc->GetFile(0);
                    spdlog::warn("missing masters: NPC {:08X} \"{}\" of {} has no race and uses the human one; the mod that holds its race is missing or too old",
                        npc->GetFormID(), RE::TESFullName::GetFullName(*npc), file ? file->GetFilename() : "no plugin");
                }
            }
            g_initItem(a_actor);
        }

        class Dismiss final : public RE::IMessageBoxCallback {
        public:
            void operator()(std::uint8_t) override {}
        };

        void Show()
        {
            if (!std::exchange(g_unshown, false))
                return;
            using fusionui::localization::Format;
            using fusionui::localization::Text;
            std::vector<std::string> lines;
            for (const auto& [plugin, needs] : g_leftOut)
                lines.push_back(Format("{} needs {}", plugin, needs));
            F4SE::GetTaskInterface()->AddUITask([text = Text("These plugins were not loaded, because a plugin they need is missing or cannot be loaded:") + "\n\n" +
                                                        Shorten(lines) + "\n\n" +
                                                        Text("Install what is missing before you load a save that uses them. Otherwise their items and quests are lost from it when you save again.")] {
                if (auto* manager = RE::MessageMenuManager::GetSingleton())
                    manager->Create("", text.c_str(), new Dismiss, RE::WARNING_TYPES::kDefault, Text("OK").c_str());
            });
        }

        class MainMenuWatch final : public RE::BSTEventSink<RE::MenuOpenCloseEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent& a_event, RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (a_event.opening && a_event.menuName == RE::MainMenu::MENU_NAME)
                    Show();
                return RE::BSEventNotifyControl::kContinue;
            }
        };
        MainMenuWatch g_watch;

        std::uintptr_t Address(const REL::VariantID& a_id) { return REL::Relocation<std::uintptr_t>{ a_id }.address(); }

        std::ptrdiff_t ForRuntime(const std::array<std::ptrdiff_t, 3>& a_offsets)
        {
            return a_offsets[REX::FModule::IsRuntimeOG() ? 0 : REX::FModule::IsRuntimeNG() ? 1 : 2];
        }

        // The calls, not the function itself: Addictol's load timer rewrites its entry and would find ours.
        void InstallLeaveOut()
        {
            const auto target = Address(ids::CompileFiles);
            g_compileFiles = reinterpret_cast<CompileFilesFn>(target);
            const std::array sites{ Address(ids::InitTES) + ForRuntime(ids::kInitTESCall), Address(ids::PerformGameReset) + ForRuntime(ids::kResetCall) };
            for (const auto site : sites) {
                if (!scaleforminit::CallsTarget(reinterpret_cast<const std::uint8_t*>(site), site, target)) {
                    spdlog::warn("missing masters unchanged: {:X} does not call TESDataHandler::CompileFiles", site);
                    return;
                }
            }
            g_trampoline.create(32);
            for (const auto site : sites)
                g_trampoline.write_call<5>(site, &CompileFiles);
            spdlog::info("missing masters: a plugin that lacks a master is left out, the others load");
        }

        template <class F>
        void InstallDetour(std::string_view a_feature, const REL::VariantID& a_id, std::span<const std::uint8_t> a_entry, F a_hook, F& a_original)
        {
            const auto site = Address(a_id);
            if (VerifySite(a_feature, site, a_entry))
                fusionframework::hooks::Install(fusionframework::hooks::Hook{ site, reinterpret_cast<void*>(a_hook), reinterpret_cast<void**>(&a_original) }, a_feature);
        }
    }

    void Install()
    {
        const auto og = VerifiedRuntime("missing masters");
        if (!og)
            return;
        // push rbp, rbx, rdi, r12, then r15 or r13; lea rbp, [rsp-80h]
        constexpr std::array<std::uint8_t, 13> kWriteOutOg{ 0x40, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x57, 0x48, 0x8D, 0x6C, 0x24, 0x80 };
        constexpr std::array<std::uint8_t, 13> kWriteOutNg{ 0x40, 0x55, 0x53, 0x57, 0x41, 0x54, 0x41, 0x55, 0x48, 0x8D, 0x6C, 0x24, 0x80 };
        // mov rax, [rcx+0E0h] (NPC); mov rdx, [rax+1B8h] (its race); mov [rcx+418h], rdx (the actor's race)
        constexpr std::array<std::uint8_t, 30> kInitItemOg{ 0x40, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x81, 0xE0, 0x00, 0x00, 0x00, 0x48, 0x8B,
            0xD9, 0x48, 0x8B, 0x90, 0xB8, 0x01, 0x00, 0x00, 0x48, 0x89, 0x91, 0x18, 0x04, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 30> kInitItemNg{ 0x40, 0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x8B, 0x81, 0xE0, 0x00, 0x00, 0x00, 0x48, 0x8B,
            0xF1, 0x48, 0x8B, 0x90, 0xB8, 0x01, 0x00, 0x00, 0x48, 0x89, 0x91, 0x18, 0x04, 0x00, 0x00 };
        InstallLeaveOut();
        InstallDetour("missing masters (Plugins.txt)", ids::WriteOut, *og ? kWriteOutOg : kWriteOutNg, &WriteOut, g_writeOut);
        InstallDetour("missing masters (NPC race)", ids::ActorInitItem, *og ? kInitItemOg : kInitItemNg, &InitItem, g_initItem);
    }

    void InstallMessage()
    {
        auto* ui = RE::UI::GetSingleton();
        if (!ui)
            return;
        ui->RegisterSink<RE::MenuOpenCloseEvent>(&g_watch);
        if (ui->GetMenuOpen(RE::MainMenu::MENU_NAME))
            Show();
    }
}
