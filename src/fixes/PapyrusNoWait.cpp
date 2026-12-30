#include "fusionframework/Game.h"
#include "PapyrusNoWait.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "FixSettings.h"
#include "PapyrusNoWaitRules.h"
#include "PatchRuntime.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <map>
#include <utility>

namespace fusionfixes::papyrusnowait {
    namespace {
        namespace ids = fusionframework::ids::Papyrus;
        using Native = RE::BSScript::NF_util::NativeFunctionBase;

        constexpr std::string_view kFeature = "Papyrus reads without a wait";
        // CanBeCalledFromTasklets, and how many virtual functions the game's native function classes have.
        constexpr std::size_t kGetter = 0x13;
        constexpr std::size_t kSlots = 0x17;

        std::atomic_bool g_on{ false };
        std::atomic_uint64_t g_answered{ 0 };

        void LogAnswered(std::uint64_t a_answered)
        {
            spdlog::info("{}: {} calls answered in the script's own turn", kFeature, a_answered);
        }

        // Script threads ask, several at once: one of them looks for changed settings, twice a second.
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
            const bool on = ReadSettings(*fusionframework::FrameworkToml().LoadShared()).papyrusNoWait;
            if (g_on.exchange(on) == on)
                return;
            spdlog::info("{}: {}", kFeature, on ? "on" : "off");
            if (const auto answered = g_answered.exchange(0); !on)
                LogAnswered(answered);
        }

        bool PlayerMovePending()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            return player && player->queuedTargetLoc.isValid;
        }

        // The game asks this when a script calls the function: yes runs it at once, no queues it for the next frame.
        template <bool Place>
        bool CanBeCalledFromTasklets(const Native* a_native)
        {
            FollowSettings();
            const bool on = g_on.load(std::memory_order_relaxed);
            if (!AnswersAtOnce(on, Place, Place && on && PlayerMovePending()))
                return a_native->isCallableFromTasklet;
            if (g_answered.fetch_add(1, std::memory_order_relaxed) + 1 == 1000)
                LogAnswered(1000);
            return true;
        }

        bool InGameCode(std::uintptr_t a_address)
        {
            static const auto text = REX::FModule::GetExecutingModule().GetSection(".text");
            return a_address >= text.GetAddress() && a_address - text.GetAddress() < text.GetSize();
        }

        // Another plugin's function under the game's name, or the game's own with a jump into another plugin at its start.
        bool Replaced(std::uintptr_t a_callback)
        {
            if (!InGameCode(a_callback))
                return true;
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(a_callback);
            if (bytes[0] == 0xFF && bytes[1] == 0x25)
                return true;
            if (bytes[0] != 0xE9)
                return false;
            std::int32_t displacement;
            std::memcpy(&displacement, bytes + 1, sizeof(displacement));
            return !InGameCode(a_callback + 5 + displacement);
        }

        RE::BSScript::IFunction* Find(RE::BSScript::ObjectTypeInfo& a_type, const RE::BSFixedString& a_name)
        {
            if (!a_type.IsLinked()) {
                for (auto* entry = a_type.GetUnlinkedFunctionIter(); entry; entry = entry->next)
                    if (entry->func && entry->func->GetName() == a_name)
                        return entry->func.get();
                return nullptr;
            }
            const auto search = [&](auto* a_functions, std::uint32_t a_count) -> RE::BSScript::IFunction* {
                for (std::uint32_t i = 0; i < a_count; ++i)
                    if (a_functions[i].func && a_functions[i].func->GetName() == a_name)
                        return a_functions[i].func.get();
                return nullptr;
            };
            auto* function = search(a_type.GetGlobalFuncIter(), a_type.GetNumGlobalFuncs());
            return function ? function : search(a_type.GetMemberFuncIter(), a_type.GetNumMemberFuncs());
        }

        // The class's own table with one answer changed. Never freed: the function object keeps it for the whole session.
        std::uintptr_t CopyTable(std::uintptr_t a_table, bool a_place)
        {
            const auto* source = reinterpret_cast<const std::uintptr_t*>(a_table) - 1;  // its type information comes first
            auto* copy = new std::uintptr_t[kSlots + 1];
            std::copy_n(source, kSlots + 1, copy);
            copy[1 + kGetter] = reinterpret_cast<std::uintptr_t>(a_place ? &CanBeCalledFromTasklets<true> : &CanBeCalledFromTasklets<false>);
            return reinterpret_cast<std::uintptr_t>(copy + 1);
        }
    }

    void Install()
    {
        if (!VerifiedRuntime(kFeature))
            return;
        const auto* game = RE::GameVM::GetSingleton();
        const auto vm = game ? game->GetVM() : nullptr;
        if (!vm) {
            spdlog::error("{}: no script machine; unchanged", kFeature);
            return;
        }
        const auto getter = REL::Relocation<std::uintptr_t>{ ids::CanBeCalledFromTasklets }.address();
        std::map<std::pair<std::uintptr_t, bool>, std::uintptr_t> tables;
        std::size_t ready = 0;
        // A script that links meanwhile would swap the function list under the search.
        const RE::BSAutoLock lock{ static_cast<RE::BSScript::Internal::VirtualMachine&>(*vm).typeInfoLock };
        for (const auto& read : kReads) {
            RE::BSTSmartPointer<RE::BSScript::ObjectTypeInfo> type;
            vm->GetScriptObjectTypeNoLoad(RE::BSFixedString(read.script), type);
            auto* function = type ? Find(*type, RE::BSFixedString(read.function)) : nullptr;
            // Only the game's own native function classes have this getter, and with it their layout.
            auto* table = reinterpret_cast<std::uintptr_t*>(function);
            if (!function || reinterpret_cast<const std::uintptr_t*>(*table)[kGetter] != getter ||
                Replaced(*reinterpret_cast<const std::uintptr_t*>(reinterpret_cast<const std::byte*>(function) + sizeof(Native)))) {
                spdlog::info("{}: {}.{} is not the game's own; it keeps its wait", kFeature, read.script, read.function);
                continue;
            }
            auto& copy = tables[{ *table, read.place }];
            if (!copy)
                copy = CopyTable(*table, read.place);
            std::atomic_ref{ *table }.store(copy, std::memory_order_release);
            ++ready;
        }
        spdlog::info("{}: {} of {} functions ready", kFeature, ready, kReads.size());
    }
}
