#include "fusionframework/Game.h"
#include "LongEffects.h"

#include "../FrameworkToml.h"
#include "../GameIDs.h"
#include "LongEffectsRules.h"
#include "PatchRuntime.h"

#include <RE/A/ActiveEffect.h>

#include <atomic>
#include <cstddef>

namespace fusionfixes::longeffects {
    namespace {
        constexpr std::string_view kFeature = "conditions of old effects";
        static_assert(offsetof(RE::ActiveEffect, elapsedSeconds) == 0x78);
        static_assert(offsetof(RE::ActiveEffect, conditionStatus) == 0x88);

        using EvaluateConditions_t = void (*)(RE::ActiveEffect*, float, bool);
        std::array<std::uintptr_t, 1> g_original{};
        std::atomic_bool g_on{ false };
        std::atomic_uint64_t g_missed{ 0 };

        // Several threads update effects, each those of its own targets.
        bool SwitchedOn()
        {
            static std::atomic_uint64_t due{ 0 };
            const auto now = ::GetTickCount64();
            auto at = due.load(std::memory_order_relaxed);
            if (now >= at && due.compare_exchange_strong(at, now + 500)) {
                const bool on = fusionframework::FrameworkToml().LoadShared()->GetBool("Fixes", "bLongEffects", false);
                if (g_on.exchange(on) != on)
                    spdlog::info("{}: {}; {} checks made so far that the game had stopped", kFeature, on ? "on" : "off", g_missed.load());
            }
            return g_on.load(std::memory_order_relaxed);
        }

        float Interval()
        {
            static const auto* setting = [] {
                auto* settings = RE::GameSettingCollection::GetSingleton();
                return settings ? settings->GetSetting("fActiveEffectConditionUpdateInterval") : nullptr;
            }();
            return setting ? setting->GetFloat() : 1.0F;
        }

        void EvaluateConditions(RE::ActiveEffect* a_effect, float a_delta, bool a_force)
        {
            const auto original = reinterpret_cast<EvaluateConditions_t>(g_original[0]);
            const auto age = a_effect->elapsedSeconds;
            if (a_force || a_effect->conditionStatus == RE::ActiveEffect::ConditionStatus::kNotAvailable || !Old(age) || !SwitchedOn())
                return original(a_effect, a_delta, a_force);
            auto& timer = *reinterpret_cast<float*>(reinterpret_cast<std::byte*>(a_effect) + fusionframework::ids::LongEffects::kUnused);
            if (!CheckDue(timer, a_delta, Interval()))
                return;
            if (age + a_delta == age && g_missed.fetch_add(1, std::memory_order_relaxed) == 0)
                spdlog::info("{}: one that is {:.0f} hours old was checked; the game had stopped", kFeature, age / 3600.0F);
            original(a_effect, a_delta, true);
        }

        constexpr std::array<std::uint8_t, 16> kEntryOg{ 0x48, 0x89, 0x5C, 0x24, 0x18, 0x57, 0x48, 0x83, 0xEC, 0x30, 0x83, 0xB9, 0x88, 0x00, 0x00, 0x00 };
        constexpr std::array<std::uint8_t, 16> kEntryAe{ 0x40, 0x53, 0x56, 0x48, 0x83, 0xEC, 0x48, 0x83, 0xB9, 0x88, 0x00, 0x00, 0x00, 0xFF, 0x41, 0x0F };
    }

    void Install()
    {
        const auto og = VerifiedRuntime(kFeature);
        if (!og)
            return;
        if (::GetModuleHandleW(L"MGEFConditionFix.dll")) {
            spdlog::info("{}: left to MGEFConditionFix.dll", kFeature);
            return;
        }
        const std::array targets{ REL::Relocation<std::uintptr_t>{ RE::ID::ActiveEffect::EvaluateConditions }.address() };
        if (VerifySite(kFeature, targets[0], *og ? kEntryOg : kEntryAe) &&
            Detour(kFeature, targets, std::array{ reinterpret_cast<std::uintptr_t>(&EvaluateConditions) }, g_original))
            spdlog::info("{}: watched from {:.0f} hours on", kFeature, kOldSeconds / 3600.0F);
    }
}
